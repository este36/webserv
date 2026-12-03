#ifndef REQUEST_PARSER
#define REQUEST_PARSER

#include "http/Request.hpp"
#include <iostream>
#include <cstddef>
#include <string>

class RequestParser
{
	http::Request	_pending_request;
	std::string		_input_buffer;
	std::size_t		_max_body_size;
	std::size_t		_cursor;
	std::size_t		_remaining;
	std::size_t 	_field_bytes;

	enum State
	{
		REQUEST_LINE,
		HEADERS,
		FIXED_BODY,
		CHUNK_SIZE,
		CHUNK_DATA,
		CHUNK_DATA_CRLF,
		TRAILERS,
		COMPLETE
	};
	State _state;

  int read_line(std::string& line, std::size_t max_size, int too_long_status); //vérifie les tailles maximales locales selon constantes locales
	int				parse_request_line(const std::string& line);
	int				parse_header_line(const std::string& line, http::Headers& destination) const;
  int       finish_headers();
public:
  explicit  RequestParser(std::size_t max_body_size);
	int				feed(const char *src, const size_t len);
  // -1 = parsing incomplet attend prochain appel, 0 = requête complète, >0 = code HTTP d'erreur
	bool			done();
	void			reset();

	const http::Request&	request();

};

#endif
