#include <iostream>
#include <exception>
#include <signal.h>
#include "ConfigParser.hpp"
#include "Server.hpp"

int main()
{
	if (signal(SIGPIPE, SIG_IGN) == SIG_ERR)
	{
		std::cerr << "Failed to ignore SIGPIPE signal" << std::endl;
		return 1;
	}
	
	//le reste du serveur...
	return 0;
}