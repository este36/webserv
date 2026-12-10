#include "HttpConnexion.hpp"
#include "RequestHandler.hpp"
#include "RequestParser.hpp"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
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

	std::string unique_tmp_path()
	{
		static unsigned long serial = 0;
		for (int attempt = 0; attempt < 1000; ++attempt)
		{
			std::ostringstream path;
			path << "/tmp/webserv_upload_handler_auto_"
				<< static_cast<long>(std::time(NULL)) << "_" << serial++;
			struct stat info;
			if (stat(path.str().c_str(), &info) < 0)
				return path.str();
		}
		return "/tmp/webserv_upload_handler_auto_fallback";
	}

	bool parse_post_request(const std::string& target,
		const std::string& body, bool include_content_length,
		http::Request& request)
	{
		std::string raw = "POST " + target + " HTTP/1.1\r\n"
			"Host: localhost\r\n";
		if (include_content_length)
		{
			std::ostringstream length;
			length << body.size();
			raw += "Content-Length: " + length.str() + "\r\n";
		}
		raw += "\r\n";
		raw += body;

		RequestParser parser(64 * 1024);
		const int status = parser.feed(raw.data(), raw.size());
		if (status != 0 || !parser.done())
			return false;
		request = parser.request();
		return request.head.method == http::METHOD_POST;
	}

	bool invoke_upload(const std::string& target, const std::string& body,
		bool include_content_length, const std::string& upload_store,
		int& status, http::Headers *headers = NULL)
	{
		http::Request request;
		if (!parse_post_request(target, body, include_content_length, request))
		{
			status = -1;
			return false;
		}

		ServerConfig server;
		LocationConfig location;
		location.upload_store = upload_store;
		http::Response response;
		net::PollTask *child =
			handle_upload(server, location, request, response);
		status = response.head().status_code;
		if (headers != NULL)
			*headers = response.head().headers;
		return child == NULL;
	}

	std::string header_value(const http::Headers& headers,
		const std::string& name)
	{
		for (http::Headers::const_iterator it = headers.begin();
			it != headers.end(); ++it)
		{
			if (it->first == name)
				return it->second;
		}
		return std::string();
	}

	bool read_file(const std::string& path, std::string& contents)
	{
		std::ifstream input(path.c_str(), std::ios::in | std::ios::binary);
		if (!input)
			return false;
		std::ostringstream output;
		output << input.rdbuf();
		if (input.bad())
			return false;
		contents = output.str();
		return true;
	}

	void test_handler_results()
	{
		const std::string file_path = unique_tmp_path();
		const std::string filename =
			file_path.substr(file_path.find_last_of('/') + 1);
		const std::string target = "/uploads/" + filename;
		const std::string body("upload\0bytes", 12);
		int status = -1;
		http::Headers headers;

		const bool handler_ok = invoke_upload(
			target, body, true, "/tmp", status, &headers);
		std::string saved_body;
		const bool file_ok = read_file(file_path, saved_body);
		const bool created = handler_ok && status == 201
			&& header_value(headers, "Location") == target
			&& file_ok && saved_body == body;
		report(created,
			"201 : crée le fichier, conserve les octets du corps et renvoie Location",
			201, status);

		const bool conflict_call = invoke_upload(
			target, body, true, "/tmp", status);
		report(conflict_call && status == 409,
			"409 : refuse de remplacer un fichier déjà présent", 409, status);

		const bool not_directory_call = invoke_upload(
			"/uploads/inside", "x", true, file_path, status);
		report(not_directory_call && status == 404,
			"404 : upload_store existe mais désigne un fichier, pas un dossier",
			404, status);

		const bool removed = std::remove(file_path.c_str()) == 0;
		report(removed, "Nettoyage du fichier temporaire créé par le test",
			0, removed ? 0 : -1);

		const bool empty_store_call = invoke_upload(
			"/uploads/file", "x", true, "", status);
		report(empty_store_call && status == 403,
			"403 : aucun upload_store n'est configuré", 403, status);

		const bool empty_body_call = invoke_upload(
			"/uploads/file", "", true, "/tmp", status);
		report(empty_body_call && status == 400,
			"400 : corps explicitement vide (Content-Length: 0)", 400, status);

		const bool absent_body_call = invoke_upload(
			"/uploads/file", "", false, "/tmp", status);
		report(absent_body_call && status == 400,
			"400 : requête POST sans corps déclaré", 400, status);

		const bool missing_name_call = invoke_upload(
			"/uploads/", "x", true, "/tmp", status);
		report(missing_name_call && status == 400,
			"400 : URI sans nom de fichier final", 400, status);

		const bool missing_store_call = invoke_upload(
			"/uploads/file", "x", true, unique_tmp_path(), status);
		report(missing_store_call && status == 404,
			"404 : upload_store inexistant", 404, status);

		const std::string impossible_store = "/" + std::string(100000, 'x');
		const bool filesystem_error_call = invoke_upload(
			"/uploads/file", "x", true, impossible_store, status);
		report(filesystem_error_call && status == 500,
			"500 : erreur système non classée à l'ouverture du fichier",
			500, status);
	}

	bool wait_for_event(int fd, short events, short& revents, int timeout_ms)
	{
		struct pollfd descriptor;
		descriptor.fd = fd;
		descriptor.events = events;
		descriptor.revents = 0;
		const int result = poll(&descriptor, 1, timeout_ms);
		if (result <= 0)
			return false;
		revents = descriptor.revents;
		return true;
	}

	bool send_all(int fd, const std::string& data)
	{
		std::size_t sent = 0;
		while (sent < data.size())
		{
			short revents = 0;
			if (!wait_for_event(fd, POLLOUT, revents, 2000))
				return false;
			const ssize_t count = send(
				fd, data.data() + sent, data.size() - sent, 0);
			if (count <= 0)
				return false;
			sent += static_cast<std::size_t>(count);
		}
		return true;
	}

	bool run_http_request(const ServerConfig& server,
		const std::string& request, std::string& response)
	{
		int sockets[2];
		if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) < 0)
			return false;

		bool completed = false;
		{
			HttpConnexion connection(
				new net::TCPClient(sockets[0]), server);
			if (send_all(sockets[1], request))
			{
				short revents = 0;
				if (wait_for_event(connection.fd(), POLLIN, revents, 2000))
				{
					net::PollTask::Result input =
						connection.resume(revents);
					if (input.status == net::PollTask::WAIT)
					{
						for (int attempt = 0; attempt < 8
							&& connection.events() == POLLOUT; ++attempt)
						{
							if (!wait_for_event(
								connection.fd(), POLLOUT, revents, 2000))
								break;
							net::PollTask::Result output =
								connection.resume(revents);
							short client_events = 0;
							if (wait_for_event(
								sockets[1], POLLIN, client_events, 100))
							{
								char buffer[2048];
								const ssize_t count = recv(
									sockets[1], buffer, sizeof(buffer), 0);
								if (count > 0)
									response.append(buffer,
										static_cast<std::size_t>(count));
							}
							if (output.status
								== net::PollTask::FINISHED)
								break;
						}
					}
				}
			}
			completed = response.find("\r\n\r\n") != std::string::npos;
		}
		close(sockets[1]);
		return completed;
	}

	int response_status(const std::string& response)
	{
		const std::size_t first_space = response.find(' ');
		if (first_space == std::string::npos
			|| first_space + 4 > response.size())
			return -1;
		return std::atoi(response.substr(first_space + 1, 3).c_str());
	}

	bool response_has_header(const std::string& response,
		const std::string& name, const std::string& value)
	{
		return response.find(name + ": " + value + "\r\n")
			!= std::string::npos;
	}

	void test_request_flow()
	{
		{
			const std::string file_path = unique_tmp_path();
			const std::string filename =
				file_path.substr(file_path.find_last_of('/') + 1);
			const std::string target = "/uploads/" + filename;
			const std::string raw =
				"POST " + target + " HTTP/1.1\r\n"
				"Host: localhost\r\n"
				"Transfer-Encoding: chunked\r\n\r\n"
				"3\r\nabc\r\n0\r\n\r\n";

			ServerConfig server;
			LocationConfig location;
			location.path = "/uploads";
			location.upload_store = "/tmp";
			location.accepts_methods.push_back("POST");
			server.location.push_back(location);

			std::string response;
			const bool exchanged =
				run_http_request(server, raw, response);
			std::string saved_body;
			const bool saved = read_file(file_path, saved_body);
			const bool created = exchanged
				&& response_status(response) == 201
				&& response_has_header(response, "Location", target)
				&& saved && saved_body == "abc";
			report(created,
				"Parcours complet : requête chunked → parseur → dispatch → POST → 201",
				201, response_status(response));
			if (saved)
				std::remove(file_path.c_str());
		}

		{
			ServerConfig server;
			LocationConfig location;
			location.path = "/uploads";
			location.accepts_methods.push_back("GET");
			server.location.push_back(location);
			const std::string raw =
				"POST /uploads/file HTTP/1.1\r\n"
				"Host: localhost\r\nContent-Length: 1\r\n\r\nx";
			std::string response;
			const bool exchanged =
				run_http_request(server, raw, response);
			const bool rejected = exchanged
				&& response_status(response) == 405
				&& response_has_header(response, "Allow", "GET");
			report(rejected,
				"Dispatch : POST interdit par la location → 405 avec Allow",
				405, response_status(response));
		}

		{
			ServerConfig server;
			server.client_max_body_size = 4;
			LocationConfig location;
			location.path = "/uploads";
			location.upload_store = "/tmp";
			location.accepts_methods.push_back("POST");
			server.location.push_back(location);
			const std::string raw =
				"POST /uploads/file HTTP/1.1\r\n"
				"Host: localhost\r\nContent-Length: 5\r\n\r\n12345";
			std::string response;
			const bool exchanged =
				run_http_request(server, raw, response);
			const bool rejected = exchanged
				&& response_status(response) == 413
				&& response_has_header(response, "Connection", "close");
			report(rejected,
				"Parseur : corps au-dessus de la limite → 413 puis fermeture",
				413, response_status(response));
		}
	}
}

int main()
{
	test_handler_results();
	test_request_flow();

	std::cout << "\nRésumé : " << g_passed << " réussis, "
		<< g_failed << " échoués." << std::endl;
	return g_failed == 0 ? 0 : 1;
}
