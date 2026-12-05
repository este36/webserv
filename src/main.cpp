#include <iostream>
#include <exception>
#include <signal.h>
#include "ConfigParser.hpp"
#include "Server.hpp"

int main()
{
	signal(SIGPIPE, SIG_IGN); 	//Ignore SIGPIPE pour éviter que le serveur ne se termine lorsqu'il écrit dans un socket fermé par le client.
	
	//le reste du serveur...
	return 0;
}