#include "HttpConnexion.hpp"
#include "ft/utils.hpp"
#include <cerrno>

static bool route_matches(const std::string& path, const std::string& route)
{
	if (route.empty()) return false;
	if (route == "/") return !path.empty() && path[0] == '/';
	if (path.compare(0, route.length(), route) != 0) return false;
	return path.length() == route.length() || route[route.length() - 1] == '/' || path[route.length()] == '/';
}

static std::string allowed_methods(const LocationConfig& location)
{
	std::string result;
	for (std::vector<std::string>::const_iterator it = location.accepts_methods.begin(); it != location.accepts_methods.end(); ++it)
	{
		if (!result.empty()) result += ", ";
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
	_should_close(false),
	_state(PERFORM_READ)
{}


HttpConnexion::~HttpConnexion()
{
	delete _client;
}


net::PollTask *HttpConnexion::dispatch_request(const http::Request& request, http::Response& response)
{
	const std::string extension = request.get_extention();
	if (extension == ".py" || extension == ".php")
		return handle_cgi(_server_config, request, response);
	if (request.head.method == http::METHOD_GET)
		return handle_get(_server_config, request, response);
	if (request.head.method != http::METHOD_POST)
	{
		response.head().status_code = 501;
		return NULL;
	}

	const LocationConfig *location = NULL;
	for (std::vector<LocationConfig>::const_iterator it = _server_config.location.begin(); it != _server_config.location.end(); ++it)
		if (route_matches(request.head.uri.path, it->path) && (location == NULL || it->path.length() > location->path.length()))
			location = &*it;
	if (location == NULL) { response.head().status_code = 404; return NULL; }

	bool is_allowed = false;
	for (std::vector<std::string>::const_iterator it = location->accepts_methods.begin(); it != location->accepts_methods.end(); ++it)
		if (*it == "POST") is_allowed = true;
	if (!is_allowed) {
		response.head().status_code = 405;
		response.head().headers.push_back(std::make_pair("Allow", allowed_methods(*location)));
		return NULL;
	}

	return handle_upload(_server_config, *location, request, response);
}


void HttpConnexion::prepare_response()
{
	_head_buffer.clear();

	if (_response.body() != NULL)
	{
		_response.head().headers.push_back(
			std::make_pair("Content-Length", ft::to_string(_response.body()->size()))
		);
	}

	if (_response.is_error())
		_response.head().headers.push_back(std::make_pair("Connection", "close"));

	_head_buffer += ft::to_string(_response.head());
}

bool HttpConnexion::should_close()
{
	return _should_close || _response.is_error();
}

void HttpConnexion::reset()
{
	_state = PERFORM_READ;
	_request_parser.reset();
	_response.reset();
}

net::PollTask::Result	HttpConnexion::resume(short revents)
{
	if (_state == PERFORM_READ && revents & POLLIN)
	{
		ssize_t ret = _client->receive();

		if (ret <= 0) // Ferme connexion si erreur ou 0 octets
			return net::PollTask::FINISHED;

		const int parse_status = _request_parser.feed(_client->received_data(), _client->received_length());

		if (parse_status > 0)
		{
			_response.head().status_code = parse_status;
			_state = PERFORM_WRITE_HEAD;
			prepare_response();
		}
		else if (_request_parser.done())
		{
			_state = PERFORM_WRITE_HEAD;

			const http::Request& request = _request_parser.request();
			
			if (http::check_header(request.head, "Connection", "close"))
				_should_close = true;

			net::PollTask *child = dispatch_request(request, _response);
			if (child != NULL)
			{
				_state = WAIT_FOR_CHILD_RESPONSE;
				return net::PollTask::Result(net::PollTask::WAIT, child);
			}

			prepare_response();
		}
	}
	else if (_state == PERFORM_WRITE_HEAD && revents & POLLOUT)
	{
		ssize_t ret = _client->send(_head_buffer.data(), _head_buffer.length());

		if (ret < 0) // fatal error, we cancel the task
			return net::PollTask::FINISHED;
		if (ret == 0)
		{
			if (_response.body() != NULL)
				_state = PERFORM_WRITE_BODY;
			else if (should_close())
				return net::PollTask::FINISHED;
			else
				reset();
		}

		_head_buffer.erase(0, ret);
	}
	else if (_state == PERFORM_WRITE_BODY && revents & POLLOUT)
	{
		ssize_t chunk_ret = _response.body()->read_chunk(_body_buffer, 4098); // arbitrary chunk size

		if (chunk_ret < 0) // fatal error, we cancel the task
			return net::PollTask::FINISHED;

		ssize_t send_ret = _client->send(_body_buffer.data(), _body_buffer.length());

		if (send_ret < 0) // fatal error, we cancel the task
			return net::PollTask::FINISHED;

		if (send_ret == 0 && chunk_ret == 0) // no more data to process in the body, and everything is now sent to client.
		{
			if (should_close())
				return net::PollTask::FINISHED;
			reset();
		}
		else
		{
			_body_buffer.erase(0, send_ret);
		}
	}
	return net::PollTask::WAIT;
}

void HttpConnexion::on_child_finished(net::PollTask*)
{
	// the child task completed his work, now we need to send the response
	_state = PERFORM_WRITE_HEAD;
	prepare_response();
}

int HttpConnexion::fd() const { return _client->fd(); }

short HttpConnexion::events() const
{
	switch (_state)
	{
		case PERFORM_WRITE_HEAD		: return POLLOUT;
		case PERFORM_WRITE_BODY		: return POLLOUT;
		case PERFORM_READ			: return POLLIN;
		case WAIT_FOR_CHILD_RESPONSE: return 0;
		default: throw std::runtime_error("unreachable");
	}
}

