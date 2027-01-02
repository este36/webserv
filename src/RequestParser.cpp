#include "RequestParser.hpp"
#include "RequestParserHelper.hpp"
#include "ft/utils.hpp"
#include <stdexcept>
#include <utility>

namespace
{
const std::size_t MAX_REQUEST_TARGET_SIZE = 16 * 1024;
// 16Kio. Choix local de taille max, au moins 8Kio selon RFC.
const std::size_t MAX_REQUEST_LINE_SIZE = MAX_REQUEST_TARGET_SIZE + 32;
const std::size_t MAX_HEADER_LINE_SIZE = 8 * 1024;
const std::size_t MAX_HEADER_SECTION_SIZE = 32 * 1024;
}

RequestParser::RequestParser(const std::size_t max_body_size) :
  _max_body_size(max_body_size),
  _cursor(0),
  _remaining(0),
  _field_bytes(0),
  _state(REQUEST_LINE)
{}

//comment: Identifie les méthodes, versions et url puis les ajoute dans Request.headers
int RequestParser::parse_request_line(const std::string& line)
{
  const std::size_t first_space = line.find(' ');
  if (first_space == std::string::npos || first_space == 0)
    return 400; // Renvoie "Bad Request"

  const std::size_t second_space = line.find(' ', first_space + 1);
  if (second_space == std::string::npos
        || second_space == first_space + 1
        || line.find(' ', second_space + 1) != std::string::npos)
    return 400;

  const std::string method = line.substr(0, first_space);
  if (!request_parser_helper::is_valid_header_name(method))
    return 400;

  const std::string raw_target = line.substr(first_space + 1, second_space - first_space - 1);

  if (raw_target.size() > MAX_REQUEST_TARGET_SIZE)
    return 414;

  const std::string version = line.substr(second_space + 1);

  if (version.size() != 8
  || version.compare(0, 5, "HTTP/") != 0
  || version[5] < '0' || version[5] > '9'
  || version[6] != '.' || version[7] < '0'
  || version[7] > '9')
    return 400;

  const int major = version[5] - '0';
  const int minor = version[7] - '0';

  if (major != 1)
    return 505; // Renvoie "HTTP Version Not Supported"

  _pending_request.head.version_major = 1;
  _pending_request.head.version_minor = (minor == 0) ? 0 : 1; //comment: Toute mineure > 1 est traitée comme 1

  const std::pair<http::URL, http::URL::ParsingResult> parsed_target = http::URL::create_from_raw_target(raw_target);
  if (parsed_target.second == http::URL::BAD_SYNTAX)
    return 400;
  if (parsed_target.second == http::URL::OUTSIDE_ROOT)
    return 403;

  if (method == "GET")
    _pending_request.head.method = http::METHOD_GET;
  else if (method == "POST")
    _pending_request.head.method = http::METHOD_POST;
  else if (method == "DELETE")
    _pending_request.head.method = http::METHOD_DELETE;
  else
    return 501; // Renvoie "Not Implemented"

  _pending_request.head.uri = parsed_target.first;
  return 0;
}

//comment: Vérifie les règles pour les headers Content_Length et Transfer_Encoding, ensuite state passe à CHUNK_SIZE
int RequestParser::finish_headers()
{
    bool has_content_length = false;
    bool has_transfer_encoding = false;
    std::size_t content_length = 0;
    std::size_t host_count = 0;
    std::string host_value;
    std::string transfer_encoding_value;

    for (http::Headers::const_iterator it =
            _pending_request.head.headers.begin();
         it != _pending_request.head.headers.end(); ++it)
    {
        const std::string name = ft::to_lower(it->first);

        if (name == "host")
        {
            ++host_count;
            if (host_count > 1)
                return 400;
                
            host_value = it->second;
            if (!request_parser_helper::is_valid_host_value(host_value))
              return 400;
        }
        else if (name == "content-length")
        {
            if (has_content_length)
                return 400;

            const int status = request_parser_helper::parse_content_length(it->second, content_length);
            if (status != 0)
                return status;
            has_content_length = true;
        }
        else if (name == "transfer-encoding")
        {
            if (has_transfer_encoding)
                transfer_encoding_value += ",";
            transfer_encoding_value += it->second;
            has_transfer_encoding = true;
        }
    }

    const bool requires_host =
        _pending_request.head.version_major == 1
        && _pending_request.head.version_minor == 1;
    if (requires_host && host_count == 0)
        return 400;

    //comment: Ce conflit n'est connu qu'après avoir parcouru tous les headers.
    if (has_content_length && has_transfer_encoding)
        return 400;

    if (has_transfer_encoding)
    {
        if (_pending_request.head.version_minor == 0)
            return 400;
        const int status = request_parser_helper::parse_transfer_encoding(
            transfer_encoding_value);
        if (status != 0)
            return status;
        _remaining = 0;
        _state = CHUNK_SIZE;
        return 0;
    }

    if (has_content_length)
    {
        if (content_length > _max_body_size)
            return 413; // Renvoie "Content Too Large"
        _remaining = content_length;
        _state = (_remaining == 0) ? COMPLETE : FIXED_BODY;
        return 0;
    }

    _state = COMPLETE;
    return 0;
}
//comment: Check des char dans headers.
int RequestParser::parse_header_line(
    const std::string& line,
    http::Headers& destination) const
{
    const std::size_t colon = line.find(':');
    if (colon == std::string::npos || colon == 0)
        return 400; // comment: Renvoie "Bad Request"

    const std::string name = line.substr(0, colon);
    if (!request_parser_helper::is_valid_header_name(name))
        return 400;

    std::size_t value_start = colon + 1;
    std::size_t value_end = line.size();

    while (value_start < value_end
        && (line[value_start] == ' ' || line[value_start] == '\t'))
        ++value_start;

    while (value_end > value_start
        && (line[value_end - 1] == ' ' || line[value_end - 1] == '\t'))
        --value_end;

    const std::string value =
        line.substr(value_start, value_end - value_start);

    for (std::size_t i = 0; i < value.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        if ((c < 32 && c != '\t') || c == 127)
            return 400;
    }
    destination.push_back(std::make_pair(name, value));
    return 0; // Success
}

int RequestParser::read_line(std::string& line, const std::size_t max_size, int too_long_status)
{
  const std::size_t end = _input_buffer.find("\r\n", _cursor);
  if (end == std::string::npos)
  {
    const std::size_t available = _input_buffer.size() - _cursor;
    if (max_size != std::string::npos && available > max_size)
      return too_long_status;
    return -1;
  }

  if (max_size != std::string::npos && end - _cursor > max_size)
    return too_long_status;

  line.assign(_input_buffer, _cursor, end - _cursor);
  _cursor = end + 2;
  return 0;
}

//comment: Boucle principale: envoie les octets reçus de façon incrémentale par recv et parse les noms et valeurs des headers, puis le body et trailers.
// Renvoie -1 = parsing incomplet attend prochain appel, 0 = requête complète, >0 = code d'erreur HTTP
int	RequestParser::feed(const char *src, const size_t len)
{
  if (len > 0)
    _input_buffer.append(src, len);

  while (_state != COMPLETE)
  {
    std::string line;
    if (_state == REQUEST_LINE)
    {
      const int line_status = read_line(line, MAX_REQUEST_LINE_SIZE, 414);
      if (line_status != 0)
        return line_status;
      const int status = parse_request_line(line);
      if (status != 0)
        return status;
      _state = HEADERS;
    }
    else if (_state == HEADERS)
    {
      const int line_status = read_line(line, MAX_HEADER_LINE_SIZE, 431);
      if (line_status != 0)
        return line_status;
      const std::size_t line_bytes = line.size() + 2; // CRLF inclus
      if (line_bytes > MAX_HEADER_SECTION_SIZE - _field_bytes)
        return 431;
      _field_bytes += line_bytes;
      if (line.empty())
      {
        const int status = finish_headers();
        if (status != 0)
          return status;
      }
      else {
        const int status = parse_header_line(line, _pending_request.head.headers);
        if (status != 0)
          return status;
      }
    }
    else if (_state == CHUNK_SIZE)
    {
      const int line_status = read_line(line, MAX_HEADER_LINE_SIZE, 400);
      if (line_status != 0)
        return line_status;
      std::size_t chunk_size = 0;
      const int status = request_parser_helper::parse_chunk_size(line, chunk_size);
      if (status != 0)
        return status;
        
      const std::size_t current_size = _pending_request.body.size();
      if (current_size > _max_body_size || chunk_size > _max_body_size - current_size)
        return 413; // Renvoie "Content Too Large"

      _remaining = chunk_size;
      if (_remaining == 0)
          _state = TRAILERS;
      else
          _state = CHUNK_DATA;
    }
    else if (_state == FIXED_BODY)
    {
        if (!request_parser_helper::consume_body_bytes(
                _pending_request.body, _input_buffer, _cursor, _remaining))
            break;
        _state = COMPLETE;
    }
    else if (_state == CHUNK_DATA)
    {
        if (!request_parser_helper::consume_body_bytes(
                _pending_request.body, _input_buffer, _cursor, _remaining))
            break;
        _state = CHUNK_DATA_CRLF;
    }
    else if (_state == CHUNK_DATA_CRLF)
    {
        const std::size_t available = _input_buffer.size() - _cursor;
        if (available < 2)
            break;
        if (_input_buffer[_cursor] != '\r' || _input_buffer[_cursor + 1] != '\n')
            return 400;
        _cursor += 2;
        _state = CHUNK_SIZE;
    }
    else if (_state == TRAILERS)
    {
        const int line_status = read_line(line, MAX_HEADER_LINE_SIZE, 431);
        if (line_status != 0)
            return line_status;
        const std::size_t line_bytes = line.size() + 2; // CRLF inclus
        if (line_bytes > MAX_HEADER_SECTION_SIZE - _field_bytes)
          return 431;

        _field_bytes += line_bytes;
        if (line.empty())
            _state = COMPLETE;
        else {
          const int status = parse_header_line(line, _pending_request.trailers);
          if (status != 0)
          return status;
        }
    }
    else
    {
      break;
    }
  }
  return (_state == COMPLETE) ? 0 : -1;
}

bool	RequestParser::done()
{
	return _state == COMPLETE;
}

void RequestParser::reset()
{
    if (!done())
        throw std::logic_error("incomplete request cannot reset");

    _input_buffer.erase(0, _cursor);
    _cursor = 0;
    _remaining = 0;
    _field_bytes = 0;
    _pending_request = http::Request();
    _state = REQUEST_LINE;
}

const http::Request&	RequestParser::request()
{
	if (!done())
		throw std::logic_error("request is not complete");
	return _pending_request;
}
