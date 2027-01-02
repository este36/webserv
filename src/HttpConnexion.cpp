#include "HttpConnexion.hpp"
#include "http/PlainBody.hpp"
#include "http/FileBody.hpp"
#include "ft/utils.hpp"
#include <sstream>
#include <algorithm>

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

static std::string create_default_error_page(const int status)
{
	std::ostringstream out;

	out <<
"<!DOCTYPE html>\r\n"
"<html lang=\"en\">\r\n"
"<head>\r\n"
"  <title>" << status << " " << http::reason_phrase(status) << "</title>\r\n"
"</head>\r\n"
"<body>\r\n"
"  <h1>" << status << " " << http::reason_phrase(status) << "</h1>\r\n"
"  <hr>\r\n"
"</body>\r\n"
"</html>\r\n";

	return out.str();
}

HttpConnexion::HttpConnexion(
			net::TCPClient *client,
			const ServerConfig& server_config) :
	_server_config(server_config),
	_client(client),
	_request_parser(server_config.client_max_body_size),
	_response(),
	_location(NULL),
	_should_close(false),
	_state(PERFORM_READ)
{}


HttpConnexion::~HttpConnexion()
{
	delete _client;
}


net::PollTask *HttpConnexion::dispatch_request(const http::Request& request, http::Response& response)
{
	_location = _server_config.find_location(request.head.uri.path);

	if (_location == NULL)
	{
		response.head().status_code = 404;
		return NULL;
	}

	// redirections are handled before knowing if the method is allowed (nginx behaviour)
	if (_location->is_redirect)
	{
		response.head().status_code = _location->redirect_code;

		if (http::status_code_class(_location->redirect_code) == 3)
		{
			response.set_header("Location", _location->redirect_url);
			return NULL;
		}

		response.set_body(new http::PlainBody(_location->redirect_url, "text/plain"));
		return NULL;
	}

	// check if the method is not allowed
	if (std::find(
			_location->accepts_methods.begin(),
			_location->accepts_methods.end(),
			ft::to_string(request.head.method)) == _location->accepts_methods.end())
	{
		response.head().status_code = 405;
		response.set_header("Allow", allowed_methods(*_location));
		return NULL;
	}

	const std::string extension = ft::get_file_extension(request.head.uri.path);

	for (std::map<std::string, std::string>::const_iterator cit = _location->cgis.begin();
			cit != _location->cgis.end(); ++cit)
	{
		if (extension == cit->first)
			return handle_cgi(*_location, *cit, request, response);
	}

	if (request.head.method == http::METHOD_GET)
		return handle_get(*_location, request, response);
	if (request.head.method == http::METHOD_POST)
		return handle_upload(*_location, request, response);
	if (request.head.method == http::METHOD_DELETE)
		return handle_delete(*_location, request, response);

	response.head().status_code = 500;
	std::cerr << "Server Error: " << __FILE__ << ":" << __LINE__ << ": unreachable" << std::endl;
	return NULL;
}


void HttpConnexion::prepare_response()
{
	_head_buffer.clear();

	if (_response.is_error())
	{
		// provide configured location error page
		if (_location != NULL && _response.body() == NULL)
		{
			std::map<int, std::string>::const_iterator page = _location->error_pages.find(_response.head().status_code);
			if (page != _location->error_pages.end())
			{
				std::string full_path = ft::append_path(_location->root, page->second);
				try {
					_response.set_body(new http::FileBody(full_path));
				} catch (const std::exception&) {
					std::cerr << "WARNING: configured error page " << full_path << " is not accessible" << std::endl;
				}
			}
		}

		// check again if the body is still NULL then provide server config error pages
		if (_response.body() == NULL && !_server_config.error_pages.empty())
		{
			std::map<int, std::string>::const_iterator page = _server_config.error_pages.find(_response.head().status_code);
			try {
				if (page != _server_config.error_pages.end())
					_response.set_body(new http::FileBody(page->second));
			} catch (const std::exception&) {
				std::cerr << "WARNING: configured error page " << page->second << " is not accessible" << std::endl;
			}
		}

		// check again if the body is still NULL, then provide default body
		if (_response.body() == NULL)
		{
			_response.set_body(
				new http::PlainBody(
					create_default_error_page(_response.head().status_code),
					"text/html"
				)
			);
		}

		_response.set_header("Connection", "close");
	}

	if (_response.head().status_code != 204)
	{
		if (_response.body() != NULL)
		{
			_response.set_header("Content-Length", ft::to_string(_response.body()->size()));
			_response.set_header("Content-Type", _response.body()->content_type());
		}
		else
			_response.set_header("Content-Length", "0");
	}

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
	_location = NULL;
}

net::PollTask::Result	HttpConnexion::resume(short revents)
{
	if (_state == PERFORM_READ && revents & POLLIN)
	{
		ssize_t ret = _client->receive();

		if (ret < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
			return net::PollTask::WAIT;
		if (ret <= 0)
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

		if (ret < 0)
		{
			if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
				return net::PollTask::WAIT;
			return net::PollTask::FINISHED;
		}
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

		if (send_ret < 0)
		{
			if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
				return net::PollTask::WAIT;
			return net::PollTask::FINISHED;
		}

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

