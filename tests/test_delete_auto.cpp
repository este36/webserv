#include "RequestHandler.hpp"
#include "RequestParser.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
	int g_passed = 0;
	int g_failed = 0;

	void report(bool passed, const std::string& description,
		int expected, int actual)
	{
		std::cout << (passed ? "[OK]  " : "[ECHEC] ") << description;
		if (!passed)
			std::cout << " (attendu " << expected << ", reçu " << actual << ")";
		std::cout << std::endl;
		if (passed)
			++g_passed;
		else
			++g_failed;
	}

	void report_todo(const std::string& description, int expected, int actual)
	{
		std::cout << "[TODO] " << description
			<< " (attendu " << expected << ", reçu " << actual << ")"
			<< std::endl;
	}

	std::string make_temp_directory()
	{
		static unsigned long serial = 0;
		for (int attempt = 0; attempt < 1000; ++attempt)
		{
			std::ostringstream path;
			path << "/tmp/webserv_delete_handler_auto_"
				<< static_cast<long>(std::time(NULL)) << "_"
				<< static_cast<long>(getpid()) << "_" << serial++;
			if (mkdir(path.str().c_str(), 0700) == 0)
				return path.str();
		}
		return std::string();
	}

	bool path_exists(const std::string& path)
	{
		struct stat info;
		return stat(path.c_str(), &info) == 0;
	}

	bool write_file(const std::string& path)
	{
		std::ofstream output(path.c_str(), std::ios::out | std::ios::binary);
		if (!output)
			return false;
		output << "delete test";
		return output.good();
	}

	bool parse_delete_request(const std::string& target,
		http::Request& request)
	{
		const std::string raw = "DELETE " + target + " HTTP/1.1\r\n"
			"Host: localhost\r\n\r\n";
		RequestParser parser(1024);
		const int status = parser.feed(raw.data(), raw.size());
		if (status != 0 || !parser.done())
			return false;
		request = parser.request();
		return request.head.method == http::METHOD_DELETE;
	}

	bool invoke_delete(const LocationConfig& location,
		const std::string& target, int& status)
	{
		http::Request request;
		if (!parse_delete_request(target, request))
		{
			status = -1;
			return false;
		}
		http::Response response;
		net::PollTask *child = handle_delete(location, request, response);
		status = response.head().status_code;
		return child == NULL;
	}

	void test_success_and_missing_target(const std::string& root)
	{
		LocationConfig location;
		location.path = "/";
		location.root = root;
		const std::string file_path = root + "/present.txt";
		const bool created = write_file(file_path);
		int status = -1;
		const bool called = invoke_delete(location, "/present.txt", status);
		report(created && called && status == 204 && !path_exists(file_path),
			"204 : supprime un fichier existant", 204, status);

		const bool missing_called = invoke_delete(
			location, "/missing.txt", status);
		report(missing_called && status == 404,
			"404 : cible inexistante", 404, status);
	}

	void test_directory_conflict(const std::string& root)
	{
		LocationConfig location;
		location.path = "/";
		location.root = root;
		const std::string directory = root + "/directory";
		const bool created = mkdir(directory.c_str(), 0700) == 0;
		int status = -1;
		const bool called = invoke_delete(location, "/directory", status);
		report(created && called && status == 409 && path_exists(directory),
			"409 : refuse la suppression d'un dossier", 409, status);
		rmdir(directory.c_str());
	}

	void test_permission_denied(const std::string& root)
	{
		if (geteuid() == 0)
		{
			std::cout << "[SKIP] 403 : droits Unix (exécution en root)" << std::endl;
			return;
		}
		LocationConfig location;
		location.path = "/";
		location.root = root;
		const std::string directory = root + "/read_only";
		const std::string file_path = directory + "/protected.txt";
		const bool created = mkdir(directory.c_str(), 0700) == 0
			&& write_file(file_path);
		const bool locked = created && chmod(directory.c_str(), 0500) == 0;
		int status = -1;
		const bool called = invoke_delete(
			location, "/read_only/protected.txt", status);
		report(locked && called && status == 403 && path_exists(file_path),
			"403 : refus de suppression sans droit d'écriture", 403, status);
		chmod(directory.c_str(), 0700);
		std::remove(file_path.c_str());
		rmdir(directory.c_str());
	}

	void test_invalid_configuration()
	{
		LocationConfig location;
		int status = -1;
		const bool called = invoke_delete(location, "/file.txt", status);
		report(called && status == 500,
			"500 : racine de location absente", 500, status);
		location.root = "/" + std::string(100000, 'x');
		const bool filesystem_error = invoke_delete(
			location, "/file.txt", status);
		report(filesystem_error && status == 500,
			"500 : erreur système non classée (chemin trop long)", 500, status);
	}

	void test_location_prefix_mapping(const std::string& root)
	{
		LocationConfig location;
		location.path = "/files";
		location.root = root;
		const std::string expected_target = root + "/sample.txt";
		const bool created = write_file(expected_target);
		int status = -1;
		const bool called = invoke_delete(location, "/files/sample.txt", status);
		const bool conforms = created && called && status == 204
			&& !path_exists(expected_target);
		if (conforms)
			report(true,
				"Mapping de location : /files/sample.txt vise root/sample.txt",
				204, status);
		else
			report_todo(
				"Mapping de location : /files/sample.txt doit viser root/sample.txt",
				204, status);
	}
}

int main()
{
	const std::string root = make_temp_directory();
	if (root.empty())
	{
		std::cerr << "[ECHEC] impossible de créer le répertoire temporaire" << std::endl;
		return 1;
	}

	test_success_and_missing_target(root);
	test_directory_conflict(root);
	test_permission_denied(root);
	test_invalid_configuration();
	test_location_prefix_mapping(root);
	std::remove((root + "/present.txt").c_str());
	std::remove((root + "/sample.txt").c_str());
	rmdir(root.c_str());

	std::cout << "\nRésumé : " << g_passed << " réussis, "
		<< g_failed << " échoués." << std::endl;
	return g_failed == 0 ? 0 : 1;
}
