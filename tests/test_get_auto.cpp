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

	std::string make_temp_directory()
	{
		static unsigned long serial = 0;
		for (int attempt = 0; attempt < 1000; ++attempt)
		{
			std::ostringstream path;
			path << "/tmp/webserv_get_handler_auto_"
				<< static_cast<long>(std::time(NULL)) << "_"
				<< static_cast<long>(getpid()) << "_" << serial++;
			if (mkdir(path.str().c_str(), 0700) == 0)
				return path.str();
		}
		return std::string();
	}

	bool write_file(const std::string& path, const std::string& content)
	{
		std::ofstream output(path.c_str(), std::ios::out | std::ios::binary);
		if (!output)
			return false;
		output << content;
		return output.good();
	}

	std::string read_body(http::Response& response)
	{
		std::string body;
		if (response.body() == NULL)
			return body;
		while (response.body()->read_chunk(body, 4096) > 0)
			;
		return body;
	}

	bool parse_get_request(const std::string& target,
		http::Request& request, int& parse_status)
	{
		const std::string raw = "GET " + target + " HTTP/1.1\r\n"
			"Host: localhost\r\n\r\n";
		RequestParser parser(1024);
		parse_status = parser.feed(raw.data(), raw.size());
		if (parse_status != 0 || !parser.done())
			return false;
		request = parser.request();
		return request.head.method == http::METHOD_GET;
	}

	bool invoke_get(const LocationConfig& location,
		const std::string& target, int& status)
	{
		http::Request request;
		int parse_status = -1;
		if (!parse_get_request(target, request, parse_status))
		{
			status = parse_status > 0 ? parse_status : -1;
			return false;
		}
		http::Response response;
		net::PollTask *child = handle_get(location, request, response);
		status = response.head().status_code;
		return child == NULL;
	}

	bool invoke_get_with_body(const LocationConfig& location,
		const std::string& target, int& status, std::string& body)
	{
		http::Request request;
		int parse_status = -1;
		if (!parse_get_request(target, request, parse_status))
		{
			status = parse_status > 0 ? parse_status : -1;
			return false;
		}
		http::Response response;
		net::PollTask *child = handle_get(location, request, response);
		status = response.head().status_code;
		body = read_body(response);
		return child == NULL;
	}

	void test_serve_regular_file(const std::string& root)
	{
		LocationConfig location;
		location.path = "/";
		location.root = root;
		const std::string content = "contenu du fichier de test";
		const bool created = write_file(root + "/page.html", content);
		int status = -1;
		std::string body;
		const bool called = invoke_get_with_body(
			location, "/page.html", status, body);
		report(created && called && status == 200 && body == content,
			"200 : sert un fichier régulier avec son contenu", 200, status);

		const bool missing_called = invoke_get(location, "/missing.html", status);
		report(missing_called && status == 404,
			"404 : ressource inexistante", 404, status);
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
		const std::string file_path = root + "/secret.txt";
		const bool created = write_file(file_path, "secret");
		const bool locked = created && chmod(file_path.c_str(), 0200) == 0;
		int status = -1;
		const bool called = invoke_get(location, "/secret.txt", status);
		report(locked && called && status == 403,
			"403 : fichier existant mais non lisible", 403, status);
		chmod(file_path.c_str(), 0600);
		std::remove(file_path.c_str());
	}

	void test_directory_not_traversable(const std::string& root)
	{
		if (geteuid() == 0)
		{
			std::cout << "[SKIP] 403 : dossier non traversable (exécution en root)" << std::endl;
			return;
		}
		LocationConfig location;
		location.path = "/";
		location.root = root;
		location.auto_index = true;
		const std::string directory = root + "/locked_dir";
		const bool created = mkdir(directory.c_str(), 0600) == 0;
		int status = -1;
		const bool called = invoke_get(location, "/locked_dir/", status);
		report(created && called && status == 403,
			"403 : répertoire lisible mais non traversable", 403, status);
		chmod(directory.c_str(), 0700);
		rmdir(directory.c_str());
	}

	void test_index_file(const std::string& root)
	{
		LocationConfig location;
		location.path = "/";
		location.root = root;
		location.index = "index.html";
		const std::string directory = root + "/with_index";
		const bool created = mkdir(directory.c_str(), 0700) == 0
			&& write_file(directory + "/index.html", "page d'accueil");
		int status = -1;
		std::string body;
		const bool called = invoke_get_with_body(
			location, "/with_index/", status, body);
		report(created && called && status == 200 && body == "page d'accueil",
			"200 : sert le fichier index d'un répertoire", 200, status);

		// même dossier visé sans slash final : même résultat
		const bool called_noslash = invoke_get_with_body(
			location, "/with_index", status, body);
		report(created && called_noslash && status == 200
			&& body == "page d'accueil",
			"200 : index servi aussi sans slash final", 200, status);
		rmdir(directory.c_str());
	}

	void test_auto_index(const std::string& root)
	{
		LocationConfig location;
		location.path = "/";
		location.root = root;
		location.auto_index = true;
		const std::string directory = root + "/listing";
		const bool created = mkdir(directory.c_str(), 0700) == 0
			&& write_file(directory + "/fichier_a.txt", "a")
			&& write_file(directory + "/fichier_b.txt", "b");
		int status = -1;
		std::string body;
		const bool called = invoke_get_with_body(location, "/listing/", status, body);
		report(created && called && status == 200
			&& body.find("fichier_a.txt") != std::string::npos
			&& body.find("fichier_b.txt") != std::string::npos,
			"200 : auto_index liste les fichiers du répertoire", 200, status);
		std::remove((directory + "/fichier_a.txt").c_str());
		std::remove((directory + "/fichier_b.txt").c_str());
		rmdir(directory.c_str());
	}

	void test_directory_forbidden(const std::string& root)
	{
		LocationConfig location;
		location.path = "/";
		location.root = root;
		const std::string directory = root + "/no_index_no_autoindex";
		const bool created = mkdir(directory.c_str(), 0700) == 0;
		int status = -1;
		const bool called = invoke_get(location, "/no_index_no_autoindex/", status);
		report(created && called && status == 403,
			"403 : répertoire sans index ni auto_index", 403, status);
		rmdir(directory.c_str());
	}

	void test_non_regular_file(const std::string& root)
	{
		LocationConfig location;
		location.path = "/";
		location.root = root;
		const std::string fifo_path = root + "/a_fifo";
		const bool created = mkfifo(fifo_path.c_str(), 0600) == 0;
		int status = -1;
		const bool called = invoke_get(location, "/a_fifo", status);
		report(created && called && status == 403,
			"403 : cible ni fichier régulier ni répertoire (fifo)", 403, status);
		std::remove(fifo_path.c_str());
	}

	void test_location_prefix_mapping(const std::string& root)
	{
		LocationConfig location;
		location.path = "/files";
		location.root = root;
		const bool created = write_file(root + "/sample.txt", "via prefixe");
		int status = -1;
		std::string body;
		const bool called = invoke_get_with_body(
			location, "/files/sample.txt", status, body);
		report(created && called && status == 200 && body == "via prefixe",
			"Mapping de location : /files/sample.txt sert root/sample.txt",
			200, status);
		std::remove((root + "/sample.txt").c_str());
	}

	void test_invalid_configuration()
	{
		LocationConfig location;
		int status = -1;
		const bool called = invoke_get(location, "/file.txt", status);
		report(called && status == 500,
			"500 : racine de location absente", 500, status);
	}

	void test_escape_outside_root()
	{
		http::Request request;
		int parse_status = -1;
		const bool parsed = parse_get_request("/../escape.txt", request,
			parse_status);
		report(!parsed && parse_status == 403,
			"403 : chemin sortant du root (../) rejeté par le parseur",
			403, parse_status);
	}

	void test_html_escaping_in_listing(const std::string& root)
	{
		LocationConfig location;
		location.path = "/";
		location.root = root;
		location.auto_index = true;
		const std::string directory = root + "/escape";
		const bool created = mkdir(directory.c_str(), 0700) == 0
			&& write_file(directory + "/<script>.txt", "x");
		int status = -1;
		std::string body;
		const bool called = invoke_get_with_body(location, "/escape/", status, body);
		report(created && called && status == 200
			&& body.find("&lt;script&gt;") != std::string::npos
			&& body.find("<script>") == std::string::npos,
			"200 : noms de fichiers échappés dans le listing HTML",
			200, status);
		std::remove((directory + "/<script>.txt").c_str());
		rmdir(directory.c_str());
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

	test_serve_regular_file(root);
	test_permission_denied(root);
	test_directory_not_traversable(root);
	test_index_file(root);
	test_auto_index(root);
	test_directory_forbidden(root);
	test_non_regular_file(root);
	test_location_prefix_mapping(root);
	test_invalid_configuration();
	test_escape_outside_root();
	test_html_escaping_in_listing(root);

	std::remove((root + "/page.html").c_str());
	rmdir(root.c_str());

	std::cout << "\nRésumé : " << g_passed << " réussis, "
		<< g_failed << " échoués." << std::endl;
	return g_failed == 0 ? 0 : 1;
}
