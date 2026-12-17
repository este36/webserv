#include "RequestHandler.hpp"

#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <fcntl.h>

static bool extract_upload_filename(const std::string& uri_path, std::string& filename)
{
	const std::string::size_type slash = uri_path.find_last_of('/');
	if (slash == std::string::npos || slash + 1 >= uri_path.length())
		return false;

	filename = uri_path.substr(slash + 1);
	if (filename == "." || filename == "..")
		return false;
	return true;
}

static int validate_upload_store(const std::string& upload_store)
{
	struct stat info;

	if (stat(upload_store.c_str(), &info) < 0 || !S_ISDIR(info.st_mode))
		return 500;
	if (access(upload_store.c_str(), X_OK) < 0
		|| access(upload_store.c_str(), W_OK) < 0)
		return 403;
	return 0;
}

static int save_upload_file(const std::string& upload_store, const std::string& filename, const std::string& body)
{
	std::string path = upload_store;
	if (path[path.length() - 1] != '/')
		path += "/";
	path += filename;

	const int fd = open(path.c_str(),
		O_WRONLY | O_CREAT | O_EXCL, 0644);
		//O_EXCL échoue si le chemin existe déjà, renvoie ensuite 409. 0644 définit les permissions, lecture uniquement pour groupe et autres utilisateurs, écriture pour le propriétaire (processus serveur)

	if (fd < 0)
	{
		const int open_error = errno;

		if (open_error == EEXIST)
			return 409;
		if (open_error == ENOENT || open_error == ENOTDIR)
			return 500;
		if (open_error == EACCES)
		{
			const int access_status = validate_upload_store(upload_store);
			return access_status == 0 ? 403 : access_status;
		}
		if (open_error == EROFS)
			return 403;
		return 500; // Erreur non classée
	}

	std::size_t written = 0;
	while (written < body.size())
	{
		const ssize_t count = write(
			fd,
			body.data() + written,
			body.size() - written);

		if (count <= 0) // Echec d'écriture
		{
			close(fd);
			return 500;
		}
		written += static_cast<std::size_t>(count);
	}

	if (close(fd) < 0) // Erreur de fermeture
		return 500;

	return 0;
}

static int validate_upload_request(const LocationConfig& location, const http::Request& request)
{
	if (location.upload_store.empty())
		return 403;
	if (request.body.empty())
		return 400;
	return 0;
}

net::PollTask *handle_upload(const LocationConfig& location, const http::Request& request, http::Response& response)
{
	const int status = validate_upload_request(location, request);
	if (status != 0)
	{
		response.head().status_code = status;
		return NULL;
	}
	std::string filename;
	if (!extract_upload_filename(request.head.uri.path, filename))
	{
		response.head().status_code = 400;
		return NULL;
	}
	const int store_status = validate_upload_store(location.upload_store);
	if (store_status != 0)
	{
		response.head().status_code = store_status;
		return NULL;
	}
	const int save_status = save_upload_file(location.upload_store, filename, request.body);
	if (save_status != 0)
	{
		response.head().status_code = save_status;
		return NULL;
	}

	response.head().status_code = 201;
	response.head().headers.push_back(
		std::make_pair("Location", request.head.uri.path));
	return NULL;
}
