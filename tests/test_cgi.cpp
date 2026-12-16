#include "CGI/CGIHandler.hpp"
#include "http/Request.hpp"
#include "http/Response.hpp"
#include "http/AStreamableBody.hpp"

#include <poll.h>
#include <iostream>
#include <string>
#include <utility>

int main(int argc, char **argv)
{
	std::string script = "var/www/cgi-bin/python-test.py";
	std::string interpreter = "/usr/bin/python3";
	std::string method_name = "GET";
	std::string body;

	if (argc > 1)
		method_name = argv[1];
	if (argc > 2)
		body = argv[2];
	if (argc > 3)
		script = argv[3];
	if (argc > 4)
		interpreter = argv[4];

	http::Request request;
	request.head.uri.path = script;
	request.head.uri.query = "name=webserv";

	if (method_name == "POST")
		request.head.method = http::METHOD_POST;
	else if (method_name == "DELETE")
		request.head.method = http::METHOD_DELETE;
	else
		request.head.method = http::METHOD_GET;

	request.body = body;
	request.head.headers.push_back(
		std::make_pair("Content-Type", "application/x-www-form-urlencoded"));

	http::Response response;
	CGIHandler *handler =
		CGIHandler::create(request, response, script, interpreter);

	if (handler == NULL)
	{
		std::cerr << "CGI creation failed" << std::endl;
		return 1;
	}

	bool finished = false;
	for (int i = 0; i < 100 && !finished; ++i)
	{
		int fd = handler->fd();
		if (fd == -1)
			break;

		struct pollfd pfd;
		pfd.fd = fd;
		pfd.events = handler->events();
		pfd.revents = 0;

		if (poll(&pfd, 1, 100) < 0)
			break;

		net::PollTask::Result result = handler->resume(pfd.revents);
		finished = result.status == net::PollTask::FINISHED;
	}

	delete handler;

	std::cout << "Status: " << response.head().status_code << std::endl;
	for (http::Headers::const_iterator it = response.head().headers.begin();
		 it != response.head().headers.end(); ++it)
	{
		std::cout << it->first << ": " << it->second << std::endl;
	}

	std::cout << std::endl;
	if (response.body() != NULL)
	{
		std::string chunk;
		while (response.body()->read_chunk(chunk, 4096) > 0)
		{
			std::cout << chunk;
			chunk.clear();
		}
		std::cout << std::endl;
	}

	return response.head().status_code >= 500 ? 1 : 0;
}
