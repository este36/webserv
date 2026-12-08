#include <iostream>
#include <exception>
#include <signal.h>
#include "ConfigParser.hpp"
#include "Server.hpp"
#include "net/TCPListener.hpp"
#include "HttpConnexionFactory.hpp"

int main(int argc, char **argv)
{
	if (argc != 2)
	{
		std::cerr << "Error: expected one argument, but got " << argc - 1 << "." << std::endl;
		std::cerr << "Usage: " << argv[0] << " <path-to-config-file>" << std::endl;
		return 1;
	}

	Config config;

	try
	{
		config = ConfigParser().parse("config/default.conf");
	}
	catch (const std::exception& e)
	{
		std::cerr << "Error: " << e.what() << std::endl;
		return 1;
	}

	// ignore SIGPIPE signals (can be triggered in CGI handlers)
	if (signal(SIGPIPE, SIG_IGN) == SIG_ERR)
	{
		std::cerr << "Failed to ignore SIGPIPE signal" << std::endl;
		return 1;
	}

	net::PollScheduler scheduler;
	scheduler.setup_signal_handlers();

	typedef std::vector<ServerConfig> ServerConfigs;
	const ServerConfigs& server_configs = config.servers;
	
	for (ServerConfigs::const_iterator it = server_configs.begin(); it != server_configs.end(); ++it)
	{
		scheduler.add(
			new net::TCPListener(
				it->server_name,
				it->port,
				HttpConnexionFactory(*it)
			)
		);
	}

	try
	{
		scheduler.run();
	}
	catch (const std::exception& e)
	{
		std::cerr << "Error: " << e.what() << std::endl;
		return 1;
	}
	return 0;
}
