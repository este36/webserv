#include "RequestParser.hpp"
#include "http/Response.hpp"
#include <exception>
#include <iostream>
#include <string>

static void print_headers(const http::Headers& headers)
{
	if (headers.empty())
	{
		std::cout << "  (empty)" << std::endl;
		return;
	}
	for (http::Headers::const_iterator it = headers.begin(); it != headers.end(); ++it)
		std::cout << "  " << it->first << ": " << it->second << std::endl;
}

static void print_request(std::size_t number, const http::Request& request)
{
	std::cout << "\n=== Request " << number << " ===\n";
	std::cout << "Method:  " << request.head.method << "\n";
	std::cout << "Version: HTTP/" << request.head.version_major
		<< "." << request.head.version_minor << "\n";
	std::cout << "URI host: " << request.head.uri.host << "\n";
	std::cout << "URI path: " << request.head.uri.path << "\n";
	std::cout << "URI query: " << request.head.uri.query << "\n";
	std::cout << "Headers:\n";
	print_headers(request.head.headers);
	std::cout << "Body (" << request.body.size() << " octets): "
		<< request.body << "\n";
	std::cout << "Trailers:\n";
	print_headers(request.trailers);
}

static void print_error_status(
	const std::string& bad_request,
	std::size_t max_body_size)
{
	RequestParser parser(max_body_size);
	const int status = parser.feed(bad_request.data(), bad_request.size());
	std::cout << status << " " << http::reason_phrase(status) << std::endl;
}

int main()
{
	const std::size_t max_body_size = 1048576;

  // Requêtes valides
  
	const std::string raw_valid_requests =
		// GET simple en HTTP/1.1 : Host obligatoire et chemin sans query.
		"GET /index.html HTTP/1.1\r\n"
		"Host: localhost\r\n"
		"\r\n"
		// GET en HTTP/1.1 avec Content-Length nul : aucun octet de corps.
		"GET /empty HTTP/1.1\r\n"
		"Host: localhost\r\n"
		"Content-Length: 0\r\n"
		"\r\n"
		// DELETE avec une query dans la cible et aucun corps.
		"DELETE /items/42?permanent=true HTTP/1.1\r\n"
		"Host: localhost\r\n"
		"\r\n"
		// POST avec Content-Length : vérifie la lecture d'un corps de 5 octets.
		"POST /upload HTTP/1.1\r\n"
		"Host: localhost\r\n"
		"Content-Type: text/plain\r\n"
		"Content-Length: 5\r\n"
		"\r\n"
		"hello"
		// GET HTTP/1.0 : Host absent, query présente et header ordinaire conservé.
		"GET /search?q=webserv&lang=fr HTTP/1.0\r\n"
		"X-Debug: yes\r\n"
		"\r\n"
		// POST chunked : plusieurs chunks, corps assemblé et trailer conservé.
		"POST /chunked HTTP/1.1\r\n"
		"Host: localhost\r\n"
		"Transfer-Encoding: chunked\r\n"
		"\r\n"
		"4\r\nWiki\r\n"
		"5\r\npedia\r\n"
		"0\r\n"
		"X-Checksum: test\r\n"
		"\r\n";

	RequestParser parser(max_body_size);
	std::size_t request_count = 0;
	
	parser.feed(raw_valid_requests.data(), raw_valid_requests.size());
	while (parser.done())
	{
		print_request(request_count + 1, parser.request());
		++request_count;
		parser.reset();
			// reset() laisse les requêtes suivantes incomplètes dans le input_buffer. A libérer lors de la fin de connexion
			
		parser.feed(NULL, 0); // demande au parser de traiter ce qui reste dans son tampon.
	}
	if (request_count != 6)
	{
		std::cout << "\nIncomplete Requests." << std::endl;
		return 1;
	}
	else
		std::cout << "\nParsed requests: " << request_count << std::endl;

// Requête fragmentée

	const std::string first_half =
		"GET /fragmented HTTP/1.1\r\nHost: loc";
	const std::string second_half = "alhost\r\n\r\n";
	RequestParser fragmented_parser(max_body_size);
	fragmented_parser.feed(first_half.data(), first_half.size());
	std::cout << "\nRequête fragmentée: actuellement "
		<< (fragmented_parser.done() ? "complète" : "incomplète")
		<< std::endl;

	fragmented_parser.feed(second_half.data(), second_half.size());
	if (fragmented_parser.done())
		print_request(request_count + 1, fragmented_parser.request());
	else
	{
		std::cout << "Erreur de requète fragmentée." << std::endl;
		return 1;
	}
	
  std::cout << "\n=== Tests de requêtes invalides ===\n\n";
  
	// Ligne de requête sans version HTTP : erreur 400.
	print_error_status("GET /missing-version\r\nHost: localhost\r\n\r\n", max_body_size);
	// Taille de chunk non hexadécimale : erreur 400.
	print_error_status("POST / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\nZ\r\n", max_body_size);
	// Content-Length supérieur à la limite de 4 octets : erreur 413.
	print_error_status("POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\n", 4);
	// Méthode PUT valide, mais non prise en charge : erreur 501.
	print_error_status("PUT / HTTP/1.1\r\nHost: localhost\r\n\r\n", max_body_size);
	// Version HTTP avec une version majeure non prise en charge : erreur 505.
	print_error_status("GET / HTTP/2.0\r\nHost: localhost\r\n\r\n", max_body_size);

	return 0;
}
