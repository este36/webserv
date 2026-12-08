#include "HttpConnexion.hpp"
#include "ft/utils.hpp"
#include <cerrno>

static bool route_matches(const std::string& path, const std::string& route)
{
	if (route == "/")
		return !path.empty() && path[0] == '/';
	if (path.compare(0, route.length(), route) != 0)
		return false;
	return path.length() == route.length()
		|| route[route.length() - 1] == '/'
		|| path[route.length()] == '/';
}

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
	_close_after_response(false)
{}


HttpConnexion::~HttpConnexion()
{
	delete _client;
}

RequestHandler HttpConnexion::dispatch_request(
					const http::Request& request,
					const LocationConfig *&selected_location,
					http::Response& response)
{
	const LocationConfig *location = NULL;
	selected_location = NULL;
	for (std::vector<LocationConfig>::const_iterator it = _server_config.location.begin();
		it != _server_config.location.end(); ++it)
	{
		if (route_matches(request.head.uri.path, it->path)
			&& (location == NULL || it->path.length() > location->path.length()))
			location = &*it;
	}
	if (location == NULL)
	{
		response.head().status_code = 404;
		return NULL;
	}
	selected_location = location;

	const std::string method = ft::to_string(request.head.method);
	bool is_allowed = false;
	for (std::vector<std::string>::const_iterator it = location->accepts_methods.begin();
		it != location->accepts_methods.end(); ++it)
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
			std::make_pair("Allow", allowed_methods(*location)));
		return NULL;
	}

	if (request.head.method == http::METHOD_POST)
		return handle_upload;

	response.head().status_code = 501;
	return NULL;


void HttpConnexion::prepare_response()
{
	_head_buffer.clear();

	const int status = _response.head().status_code;
	const bool body_forbidden = (status >= 100 && status < 200) || status == 204 || status == 304;

	if (!body_forbidden)
	{
		const std::size_t body_size =
			_response.body() != NULL ? _response.body()->size() : 0;

		_response.head().headers.push_back(
			std::make_pair("Content-Length", ft::to_string(body_size)));
	}
	_head_buffer += ft::to_string(_response.head());
}

net::PollTask::Result	HttpConnexion::resume(short revents)
{
	if (_state == PERFORM_READ && revents & POLLIN)
	{
		ssize_t ret = _client->receive();

		if (ret < 0)
		{
			if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
				return net::PollTask::Result(net::PollTask::WAIT, NULL);

			return net::PollTask::Result(net::PollTask::FINISHED, NULL);
		}
		if (ret == 0)
			return net::PollTask::Result(net::PollTask::FINISHED, NULL);

		const int parse_status = _request_parser.feed(_client->received_data(), _client->received_length());

		if (parse_status > 0)
		{
			_response.head().status_code = parse_status;
			_response.head().headers.push_back(
				std::make_pair("Connection", "close"));

			_close_after_response = true;
			_state = PERFORM_WRITE_HEAD;
			prepare_response();
		}
		else if (parse_status == 0)
		{
			_state = PERFORM_WRITE_HEAD;

			const http::Request& request = _request_parser.request();

			const LocationConfig *location = NULL;
			RequestHandler handler = dispatch_request(request, location, _response);
			if (handler != NULL)
			{
				net::PollTask *child = handler(_server_config, *location, request, _response);
				if (child != NULL)
				{
					_state = WAIT_FOR_CHILD_RESPONSE;
					return net::PollTask::Result(net::PollTask::WAIT, child);
				}
			}
			prepare_response();
		}
	}
	else if (_state == PERFORM_WRITE_HEAD && revents & POLLOUT)
	{
		ssize_t ret = _client->send(_head_buffer.data(), _head_buffer.length());

		if (ret < 0) // fatal error, we cancel the task
			return net::PollTask::Result(net::PollTask::FINISHED, NULL);
		if (ret == 0)
		{
			if (_response.body() != NULL)
				_state = PERFORM_WRITE_BODY;
			else if (_close_after_response) //FINISHED en cas d'erreur dans le parsing de requête.
				return net::PollTask::Result(net::PollTask::FINISHED, NULL);
			else
			{
				_state = PERFORM_READ; // no more data to send, back to reading
				_response.reset();
				_request_parser.reset();
			}
		}

		_head_buffer.erase(0, ret);
	}
	else if (_state == PERFORM_WRITE_BODY && revents & POLLOUT)
	{
		ssize_t chunk_ret = _response.body()->read_chunk(_body_buffer, 4098); // arbitrary chunk size

		if (chunk_ret < 0) // fatal error, we cancel the task
			return net::PollTask::Result(net::PollTask::FINISHED, NULL);

		ssize_t send_ret = _client->send(_body_buffer.data(), _body_buffer.length());

		if (send_ret < 0) // fatal error, we cancel the task
			return net::PollTask::Result(net::PollTask::FINISHED, NULL);

		if (send_ret == 0 && chunk_ret == 0) // no more data to process in the body, and everything is now sent to client.
		{
			_state = PERFORM_READ;
			_response.reset();
			_request_parser.reset();
		}
		else
		{
			_body_buffer.erase(0, send_ret);
		}
	}
	return net::PollTask::Result(net::PollTask::WAIT, NULL);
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

