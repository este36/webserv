#include "HttpConnexion.hpp"
#include "ft/utils.hpp"

static std::string allowed_methods(const LocationConfig& location)
{
	std::string result;
	for (std::vector<std::string>::const_iterator it = location.accepts_methods.begin();
		it != location.accepts_methods.end(); ++it)
	{
		if (!result.empty())
			result += ", ";
		result += *it;
	}
	return result;
}

HttpConnexion::HttpConnexion(
	net::TCPClient *client,
	const ServerConfig& server_config) :
	_server_config(server_config),
	_client(client),
	_request_parser(server_config.client_max_body_size),
	_state(PERFORM_READ),
	_should_close(false)
{}

HttpConnexion::~HttpConnexion()
{
	delete _client;
}

RequestHandler HttpConnexion::dispatch_request(
	const http::Request& request,
	const LocationConfig *&selected_location,
	bool& is_cgi,
	http::Response& response)
{
	selected_location = _server_config.find_location(request.head.uri.path);
	is_cgi = false;
	if (selected_location == NULL)
	{
		response.head().status_code = 404;
		return NULL;
	}

	const std::string method = ft::to_string(request.head.method);
	bool is_allowed = false;
	for (std::vector<std::string>::const_iterator it = selected_location->accepts_methods.begin();
		it != selected_location->accepts_methods.end(); ++it)
	{
		if (*it == method)
		{
			is_allowed = true;
			break;
		}
	}
	if (!is_allowed)
	{
		response.head().status_code = 405;
		response.head().headers.push_back(
			std::make_pair("Allow", allowed_methods(*selected_location)));
		return NULL;
	}

	const std::string extension = request.get_extention();
	if (!extension.empty() && selected_location->cgis.find(extension) != selected_location->cgis.end())
	{
		is_cgi = true;
		return NULL;
	}

	if (request.head.method == http::METHOD_GET)
		return handle_get;
	if (request.head.method == http::METHOD_POST)
		return handle_upload;

	response.head().status_code = 501;
	return NULL;
}

void HttpConnexion::prepare_response()
{
	_head_buffer.clear();

	const int status = _response.head().status_code;
	const bool body_forbidden = (status >= 100 && status < 200) || status == 204 || status == 304;
	bool has_content_length = false;
	for (http::Headers::iterator it = _response.head().headers.begin();
		it != _response.head().headers.end();)
	{
		if (ft::to_lower(it->first) == "content-length")
		{
			if (body_forbidden || has_content_length)
				it = _response.head().headers.erase(it);
			else
			{
				it->second = ft::to_string(
					_response.body() != NULL ? _response.body()->size() : 0);
				has_content_length = true;
				++it;
			}
		}
		else
			++it;
	}
	if (!body_forbidden && !has_content_length)
		_response.head().headers.push_back(std::make_pair(
			"Content-Length",
			ft::to_string(_response.body() != NULL ? _response.body()->size() : 0)));

	if (should_close())
	{
		bool has_connection_header = false;
		for (http::Headers::iterator it = _response.head().headers.begin();
			it != _response.head().headers.end(); ++it)
		{
			if (ft::to_lower(it->first) == "connection")
			{
				it->second = "close";
				has_connection_header = true;
			}
		}
		if (!has_connection_header)
			_response.head().headers.push_back(std::make_pair("Connection", "close"));
	}
	_head_buffer += ft::to_string(_response.head());
}

bool HttpConnexion::should_close() const
{
	return _should_close || _response.is_error();
}

void HttpConnexion::reset()
{
	_state = PERFORM_READ;
	_request_parser.reset();
	_response.reset();
	_head_buffer.clear();
	_body_buffer.clear();
}

net::PollTask::Result HttpConnexion::resume(short revents)
{
	int parse_status = -1;
	if (_state == PERFORM_READ && (revents & POLLIN))
	{
		ssize_t ret = _client->receive();
		if (ret <= 0)
			return net::PollTask::FINISHED;

		parse_status = _request_parser.feed(_client->received_data(), _client->received_length());
	}
	else if (_state == PERFORM_WRITE_HEAD && (revents & POLLOUT))
	{
		ssize_t ret = _client->send(_head_buffer.data(), _head_buffer.length());
		if (ret < 0)
			return net::PollTask::FINISHED;

		if (ret == 0)
		{
			if (_response.body() != NULL)
				_state = PERFORM_WRITE_BODY;
			else if (should_close())
				return net::PollTask::FINISHED;
			else
			{
				reset();
				parse_status = _request_parser.feed(NULL, 0);
			}
		}
		else
			_head_buffer.erase(0, ret);
	}
	else if (_state == PERFORM_WRITE_BODY && (revents & POLLOUT))
	{
		ssize_t chunk_ret = _response.body()->read_chunk(_body_buffer, 4098);
		if (chunk_ret < 0)
			return net::PollTask::FINISHED;

		ssize_t send_ret = _client->send(_body_buffer.data(), _body_buffer.length());
		if (send_ret < 0)
			return net::PollTask::FINISHED;

		if (send_ret == 0 && chunk_ret == 0)
		{
			if (should_close())
				return net::PollTask::FINISHED;
			reset();
			parse_status = _request_parser.feed(NULL, 0);
		}
		else
			_body_buffer.erase(0, send_ret);
	}

	if (parse_status > 0)
	{
		_response.head().status_code = parse_status;
		_should_close = true;
		_state = PERFORM_WRITE_HEAD;
		prepare_response();
	}
	else if (parse_status == 0)
	{
		_state = PERFORM_WRITE_HEAD;
		const http::Request& request = _request_parser.request();

		if (http::check_header(request.head, "Connection", "close"))
			_should_close = true;

		const LocationConfig *location = NULL;
		bool is_cgi = false;
		RequestHandler handler = dispatch_request(request, location, is_cgi, _response);

		net::PollTask *child = NULL;
		if (is_cgi)
			child = handle_cgi(_server_config, request, _response);
		else if (handler != NULL)
			child = handler(*location, request, _response);

		if (child != NULL)
		{
			_state = WAIT_FOR_CHILD_RESPONSE;
			return net::PollTask::Result(net::PollTask::WAIT, child);
		}
		prepare_response();
	}

	return net::PollTask::WAIT;
}

void HttpConnexion::on_child_finished(net::PollTask*)
{
	_state = PERFORM_WRITE_HEAD;
	prepare_response();
}

int HttpConnexion::fd() const { return _client->fd(); }

short HttpConnexion::events() const
{
	switch (_state)
	{
		case PERFORM_WRITE_HEAD: return POLLOUT;
		case PERFORM_WRITE_BODY: return POLLOUT;
		case PERFORM_READ: return POLLIN;
		case WAIT_FOR_CHILD_RESPONSE: return 0;
		default: throw std::runtime_error("unreachable");
	}
}
