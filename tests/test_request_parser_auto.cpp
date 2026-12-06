#include "RequestParser.hpp"

#include <iostream>
#include <string>

namespace
{
	const std::size_t TARGET_LIMIT = 16 * 1024;
	const std::size_t HEADER_LINE_LIMIT = 8 * 1024;
	const std::size_t HEADER_SECTION_LIMIT = 32 * 1024;
	const std::size_t BODY_LIMIT = 8;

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

	void expect_status(const std::string& description,
		const std::string& raw, std::size_t max_body_size, int expected)
	{
		RequestParser parser(max_body_size);
		const int actual = parser.feed(raw.data(), raw.size());
		report(actual == expected, description, expected, actual);
	}

	void expect_complete(const std::string& description,
		const std::string& raw, std::size_t max_body_size,
		const std::string& expected_body,
		http::MethodEnum expected_method = http::METHOD_GET)
	{
		RequestParser parser(max_body_size);
		const int status = parser.feed(raw.data(), raw.size());
		const bool passed = status == 0 && parser.done()
			&& parser.request().body == expected_body
			&& parser.request().head.method == expected_method;
		std::cout << (passed ? "[OK]  " : "[ECHEC] ") << description;
		if (!passed)
			std::cout << " (feed=" << status
				<< ", terminé=" << (parser.done() ? "oui" : "non")
				<< ", corps attendu=" << expected_body.size()
				<< " octets, reçu="
				<< (parser.done() ? parser.request().body.size() : 0)
				<< " octets)";
		std::cout << std::endl;
		if (passed)
			++g_passed;
		else
			++g_failed;
	}

	std::string request_with_target(const std::string& target)
	{
		return "GET " + target + " HTTP/1.1\r\nHost: localhost\r\n\r\n";
	}

	std::string header_block_of_size(std::size_t total_size)
	{
		// Le total compte les CRLF des champs et le CRLF final.
		std::string block = "Host: x\r\n";
		if (total_size < block.size() + 2)
			return std::string();
		std::size_t filler = total_size - block.size() - 2;
		while (filler > 0)
		{
			std::size_t line_bytes = filler;
			if (line_bytes > HEADER_LINE_LIMIT + 2)
				line_bytes = HEADER_LINE_LIMIT + 2;
			if (filler > line_bytes && filler - line_bytes < 4)
				line_bytes -= 4 - (filler - line_bytes);
			if (line_bytes < 4)
				return std::string();
			const std::size_t value_size = line_bytes - 4;
			block += "X:" + std::string(value_size, 'a') + "\r\n";
			filler -= line_bytes;
		}
		block += "\r\n";
		return block;
	}

	std::string filler_fields_of_size(std::size_t filler)
	{
		std::string fields;
		while (filler > 0)
		{
			std::size_t line_bytes = filler;
			if (line_bytes > HEADER_LINE_LIMIT + 2)
				line_bytes = HEADER_LINE_LIMIT + 2;
			if (filler > line_bytes && filler - line_bytes < 4)
				line_bytes -= 4 - (filler - line_bytes);
			if (line_bytes < 4)
				return std::string();
			fields += "X:" + std::string(line_bytes - 4, 'a') + "\r\n";
			filler -= line_bytes;
		}
		return fields;
	}

	std::string request_with_header_section_size(std::size_t size)
	{
		return "GET / HTTP/1.1\r\n" + header_block_of_size(size);
	}

	std::string request_with_header_line_size(std::size_t line_size)
	{
		if (line_size < 2)
			return std::string();
		return "GET / HTTP/1.1\r\nHost: x\r\nX:"
			+ std::string(line_size - 2, 'a') + "\r\n\r\n";
	}

	void test_valid_requests()
	{
		const std::string prefix = "Host: localhost\r\n\r\n";
		expect_complete("GET HTTP/1.1 simple avec Host",
			"GET / HTTP/1.1\r\n" + prefix, 32, "", http::METHOD_GET);
		expect_complete("POST HTTP/1.1 avec Content-Length et corps exact",
			"POST /upload HTTP/1.1\r\nHost: localhost\r\n"
			"Content-Length: 5\r\n\r\nhello", 32, "hello", http::METHOD_POST);
		expect_complete("DELETE avec query string",
			"DELETE /items/7?force=1 HTTP/1.1\r\n" + prefix,
			32, "", http::METHOD_DELETE);
		expect_complete("HTTP/1.0 accepte sans Host",
			"GET /legacy HTTP/1.0\r\n\r\n", 32, "");
		expect_complete("Content-Length nul termine le corps sans attendre d'octet",
			"POST /empty HTTP/1.1\r\nHost: localhost\r\n"
			"Content-Length: 0\r\n\r\n", 32, "", http::METHOD_POST);
		expect_complete("Content-Length avec chiffres décimaux et OWS autour de la valeur",
			"POST / HTTP/1.1\r\nHost: localhost\r\n"
			"Content-Length:\t3 \t\r\n\r\nabc", 32, "abc", http::METHOD_POST);
		expect_complete("Cible en forme absolute-form HTTP acceptée par l'URL parser",
			"GET http://example.test/path HTTP/1.1\r\nHost: localhost\r\n\r\n",
			32, "");
		RequestParser future_minor(32);
		const std::string future_minor_raw =
			"GET / HTTP/1.2\r\nHost: localhost\r\n\r\n";
		const int future_minor_status = future_minor.feed(
			future_minor_raw.data(), future_minor_raw.size());
		const bool future_minor_ok = future_minor_status == 0
			&& future_minor.done()
			&& future_minor.request().head.version_major == 1
			&& future_minor.request().head.version_minor == 1;
		report(future_minor_ok,
			"Version HTTP/1.2 traitée avec les règles HTTP/1.1",
			0, future_minor_status);
	}

	void test_incremental_and_pipeline()
	{
		const std::string first = "POST /split HTTP/1.1\r\nHost: localhost\r\n"
			"Content-Length: 5\r\n\r\nhe";
		RequestParser parser(32);
		int status = parser.feed(first.data(), first.size());
		report(status == -1 && !parser.done(),
			"Flux fragmenté : en-têtes reçus mais corps incomplet => attente (-1)",
			-1, status);
		const std::string rest = "llo";
		status = parser.feed(rest.data(), rest.size());
		report(status == 0 && parser.done() && parser.request().body == "hello",
			"Flux fragmenté : réception du reste termine le corps", 0, status);

		RequestParser fragmented_chunked(32);
		const std::string chunk_part1 = "POST / HTTP/1.1\r\nHost: x\r\n"
			"Transfer-Encoding: chunked\r\n\r\n2\r\nab\r";
		status = fragmented_chunked.feed(chunk_part1.data(), chunk_part1.size());
		const bool waits_for_chunk_crlf = status == -1 && !fragmented_chunked.done();
		const std::string chunk_part2 = "\n0\r\n\r\n";
		status = fragmented_chunked.feed(chunk_part2.data(), chunk_part2.size());
		report(waits_for_chunk_crlf && status == 0 && fragmented_chunked.done()
			&& fragmented_chunked.request().body == "ab",
			"Chunk fragmenté entre données et CRLF : attente puis terminaison correcte",
			0, status);

		const std::string two = "GET /one HTTP/1.1\r\nHost: localhost\r\n\r\n"
			"GET /two HTTP/1.1\r\nHost: localhost\r\n\r\n";
		RequestParser pipelined(32);
		status = pipelined.feed(two.data(), two.size());
		bool first_ok = status == 0 && pipelined.done()
			&& pipelined.request().head.uri.path == "/one";
		pipelined.reset();
		status = pipelined.feed(NULL, 0);
		bool second_ok = status == 0 && pipelined.done()
			&& pipelined.request().head.uri.path == "/two";
		report(first_ok && second_ok,
			"Deux requêtes pipelinées sont séparées par reset() sans perdre les octets suivants",
			0, (first_ok && second_ok) ? 0 : status);

		RequestParser incomplete(32);
		const std::string partial = "GET / HTTP/1.1\r\nHost: local";
		status = incomplete.feed(partial.data(), partial.size());
		report(status == -1 && !incomplete.done(),
			"Ligne de header fragmentée reste en attente, sans faux succès", -1, status);
	}

	void test_request_line_and_target_errors()
	{
		expect_status("Ligne de requête sans version => 400",
			"GET /missing-version\r\nHost: x\r\n\r\n", 32, 400);
		expect_status("Méthode absente => 400",
			" / HTTP/1.1\r\nHost: x\r\n\r\n", 32, 400);
		expect_status("Cible absente => 400",
			"GET  HTTP/1.1\r\nHost: x\r\n\r\n", 32, 400);
		expect_status("Séparateurs supplémentaires dans la request-line => 400",
			"GET /path extra HTTP/1.1\r\nHost: x\r\n\r\n", 32, 400);
		expect_status("Version mal formée => 400",
			"GET / HTTP/1.x\r\nHost: x\r\n\r\n", 32, 400);
		expect_status("Version majeure non prise en charge => 505",
			"GET / HTTP/2.0\r\nHost: x\r\n\r\n", 32, 505);
		expect_status("Méthode token valide mais non implémentée (PUT) => 501",
			"PUT / HTTP/1.1\r\nHost: x\r\n\r\n", 32, 501);
		expect_status("Méthode sensible à la casse : get n'est pas GET => 501",
			"get / HTTP/1.1\r\nHost: x\r\n\r\n", 32, 501);
		expect_status("Caractère invalide dans le token de méthode => 400",
			"GE(T / HTTP/1.1\r\nHost: x\r\n\r\n", 32, 400);
		expect_status("Cible contenant un fragment # refusée => 400",
			"GET /path#fragment HTTP/1.1\r\nHost: x\r\n\r\n", 32, 400);
		expect_status("Pourcentage d'URL incomplet ou non hexadécimal => 400",
			"GET /bad%Q0 HTTP/1.1\r\nHost: x\r\n\r\n", 32, 400);
		expect_status("Cible dépassant 16 KiB => 414",
			request_with_target("/" + std::string(TARGET_LIMIT, 'a')), 32, 414);

		expect_complete("Cible de 16 KiB acceptée à la limite locale",
			request_with_target("/" + std::string(TARGET_LIMIT - 1, 'a')),
			32, "");
	}

	void test_header_rules()
	{
		expect_status("HTTP/1.1 sans Host => 400",
			"GET / HTTP/1.1\r\n\r\n", 32, 400);
		expect_status("Deux champs Host => 400",
			"GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n", 32, 400);
		expect_status("Host vide => 400",
			"GET / HTTP/1.1\r\nHost:\r\n\r\n", 32, 400);
		expect_status("Host avec espace interne => 400",
			"GET / HTTP/1.1\r\nHost: invalid host\r\n\r\n", 32, 400);
		expect_status("Port Host non numérique => 400",
			"GET / HTTP/1.1\r\nHost: localhost:abc\r\n\r\n", 32, 400);
		expect_status("Champ sans deux-points => 400",
			"GET / HTTP/1.1\r\nHost: x\r\nBroken\r\n\r\n", 32, 400);
		expect_status("Nom de champ avec espace interdit => 400",
			"GET / HTTP/1.1\r\nHost: x\r\nBad Name: v\r\n\r\n", 32, 400);
		const std::string control_value = "GET / HTTP/1.1\r\nHost: x\r\nX: "
			+ std::string("a\x01" "b", 3) + "\r\n\r\n";
		expect_status("Valeur de champ avec caractère de contrôle => 400",
			control_value, 32, 400);
		expect_status("Ligne de champ de 8193 octets => 431",
			request_with_header_line_size(HEADER_LINE_LIMIT + 1), 32, 431);
		expect_complete("Ligne de champ de 8192 octets acceptée à la limite locale",
			request_with_header_line_size(HEADER_LINE_LIMIT), 32, "");
		expect_status("Section d'en-têtes totale de 32769 octets => 431",
			request_with_header_section_size(HEADER_SECTION_LIMIT + 1), 32, 431);
		expect_complete("Section d'en-têtes totale de 32768 octets acceptée à la limite locale",
			request_with_header_section_size(HEADER_SECTION_LIMIT), 32, "");
	}

	void test_content_length()
	{
		expect_status("Content-Length vide => 400",
			"POST / HTTP/1.1\r\nHost: x\r\nContent-Length:\r\n\r\n", 32, 400);
		expect_status("Content-Length négatif => 400",
			"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: -1\r\n\r\n", 32, 400);
		expect_status("Content-Length non décimal => 400",
			"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 1x\r\n\r\n", 32, 400);
		expect_status("Content-Length en dépassement de size_t => 400",
			"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 999999999999999999999999999999999999999999999999\r\n\r\n",
			32, 400);
		expect_status("Content-Length dupliqué => 400 (rejet permis par RFC 9110)",
			"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 1\r\n"
			"Content-Length: 1\r\n\r\na", 32, 400);
		expect_status("Corps fixe dépassant la limite configurée => 413",
			"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 9\r\n\r\n", BODY_LIMIT, 413);
		expect_complete("Corps fixe exactement à la limite configurée accepté",
			"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 8\r\n\r\n12345678",
			BODY_LIMIT, "12345678", http::METHOD_POST);
		const std::string binary_request =
			"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\n\r\n"
			+ std::string("a\0b", 3);
		expect_complete("Corps binaire avec NUL conservé octet pour octet",
			binary_request,
			BODY_LIMIT, std::string("a\0b", 3), http::METHOD_POST);
	}

	void test_transfer_encoding()
	{
		expect_complete("Transfer-Encoding: chunked décode un chunk et le zero-chunk",
			"POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n"
			"5\r\nhello\r\n0\r\n\r\n", BODY_LIMIT, "hello", http::METHOD_POST);
		expect_complete("Nom de codage chunked accepté sans tenir compte de la casse",
			"POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: Chunked\r\n\r\n"
			"1\r\nx\r\n0\r\n\r\n", BODY_LIMIT, "x", http::METHOD_POST);
		expect_status("Champs Transfer-Encoding répétés sont combinés en liste, codage inconnu => 501",
			"POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: gzip\r\n"
			"Transfer-Encoding: chunked\r\n\r\n", BODY_LIMIT, 501);
		expect_status("Codage précédent non pris en charge avant chunked => 501",
			"POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: gzip, chunked\r\n\r\n",
			BODY_LIMIT, 501);
		expect_status("Transfer-Encoding sans chunked final => 400",
			"POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: gzip\r\n\r\n",
			BODY_LIMIT, 400);
		expect_status("chunked suivi d'un autre codage => 400",
			"POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked, gzip\r\n\r\n",
			BODY_LIMIT, 400);
		expect_status("Liste Transfer-Encoding avec élément vide => 400",
			"POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked,\r\n\r\n",
			BODY_LIMIT, 400);
		expect_status("Transfer-Encoding vide => 400",
			"POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding:\r\n\r\n",
			BODY_LIMIT, 400);
		expect_status("Content-Length et Transfer-Encoding ensemble => 400",
			"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 1\r\n"
			"Transfer-Encoding: chunked\r\n\r\n", BODY_LIMIT, 400);
		expect_status("Transfer-Encoding refusé en HTTP/1.0 par ce parseur => 400",
			"POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n",
			BODY_LIMIT, 400);
	}

	void test_chunked_body()
	{
		const std::string headers = "POST / HTTP/1.1\r\nHost: x\r\n"
			"Transfer-Encoding: chunked\r\n\r\n";
		expect_complete("Plusieurs chunks sont concaténés dans le corps déchunké",
			headers + "2\r\nWi\r\n3\r\nki!\r\n0\r\n\r\n",
			BODY_LIMIT, "Wiki!", http::METHOD_POST);
		expect_complete("Extension inconnue syntaxiquement valide est ignorée, données gardées",
			headers + "3;name=token;quoted=\"ok\"\r\nabc\r\n0;end=yes\r\n\r\n",
			BODY_LIMIT, "abc", http::METHOD_POST);
		expect_complete("Espaces BWS avant le point-virgule d'extension sont tolérés",
			headers + "1 ;name=value\r\nx\r\n0\r\n\r\n",
			BODY_LIMIT, "x", http::METHOD_POST);
		expect_status("Taille de chunk sans chiffre hexadécimal => 400",
			headers + "\r\n", BODY_LIMIT, 400);
		expect_status("Taille de chunk non hexadécimale => 400",
			headers + "Z\r\n", BODY_LIMIT, 400);
		expect_status("Taille de chunk avec espaces sans extension => 400",
			headers + "1 \r\n", BODY_LIMIT, 400);
		expect_status("Numéral hexadécimal dépassant size_t => 400",
			headers + "FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF\r\n", BODY_LIMIT, 400);
		expect_status("Chunk individuel supérieur à la limite configurée => 413",
			headers + "9\r\n", BODY_LIMIT, 413);
		expect_status("Somme des chunks supérieure à la limite configurée => 413",
			headers + "5\r\n12345\r\n4\r\n", BODY_LIMIT, 413);
		expect_complete("Corps chunked exactement à la limite configurée accepté",
			headers + "4\r\n1234\r\n4\r\n5678\r\n0\r\n\r\n",
			BODY_LIMIT, "12345678", http::METHOD_POST);
		expect_status("CRLF manquant après les données d'un chunk => 400",
			headers + "1\r\nxX\r\n0\r\n\r\n", BODY_LIMIT, 400);
	}

	void test_trailers_and_trailer_limits()
	{
		const std::string headers = "POST / HTTP/1.1\r\nHost: x\r\n"
			"Transfer-Encoding: chunked\r\n\r\n";
		RequestParser parser(BODY_LIMIT);
		const std::string raw = headers + "1\r\na\r\n0\r\nX-Checksum: yes\r\n\r\n";
		const int status = parser.feed(raw.data(), raw.size());
		const bool trailer_kept_separate = status == 0 && parser.done()
			&& parser.request().body == "a"
			&& parser.request().trailers.size() == 1
			&& parser.request().trailers[0].first == "X-Checksum"
			&& parser.request().head.headers.size() == 2;
		report(trailer_kept_separate,
			"Trailer conservé séparément des headers initiaux après déchunking", 0, status);

		expect_status("Trailer mal formé sans deux-points => 400",
			headers + "0\r\nNot-A-Field\r\n\r\n", BODY_LIMIT, 400);
		expect_status("Ligne de trailer dépassant 8 KiB => 431",
			headers + "0\r\nX:" + std::string(HEADER_LINE_LIMIT - 1, 'a')
			+ "\r\n\r\n", BODY_LIMIT, 431);
		expect_complete("Ligne de trailer de 8 KiB acceptée",
			headers + "0\r\nX:" + std::string(HEADER_LINE_LIMIT - 2, 'a')
			+ "\r\n\r\n", BODY_LIMIT, "", http::METHOD_POST);
	}

	void test_header_and_trailer_combined_limit()
	{
		// La limite courante compte la section initiale et les trailers ensemble.
		// On utilise un trailer qui fait dépasser le plafond après des headers valides.
		const std::string host = "Host: x\r\n";
		const std::string transfer = "Transfer-Encoding: chunked\r\n";
		const std::size_t initial_total = HEADER_SECTION_LIMIT - 8 * 1024;
		const std::size_t fixed = host.size() + transfer.size() + 2;
		const std::string initial_headers = host + transfer
			+ filler_fields_of_size(initial_total - fixed) + "\r\n";
		const std::string raw = "POST / HTTP/1.1\r\n" + initial_headers
			+ "0\r\nX:" + std::string(HEADER_LINE_LIMIT - 2, 'a')
			+ "\r\n\r\n";
		expect_status("Section cumulée headers + trailer au-delà de 32 KiB => 431",
			raw, BODY_LIMIT, 431);
	}
}

int main()
{
	std::cout << "=== Tests RequestParser (portée projet + RFC HTTP/1.1) ==="
		<< std::endl;
	test_valid_requests();
	test_incremental_and_pipeline();
	test_request_line_and_target_errors();
	test_header_rules();
	test_content_length();
	test_transfer_encoding();
	test_chunked_body();
	test_trailers_and_trailer_limits();
	test_header_and_trailer_combined_limit();
	std::cout << "\nRésultat : " << g_passed << " réussis, "
		<< g_failed << " échoués." << std::endl;
	return g_failed == 0 ? 0 : 1;
}
