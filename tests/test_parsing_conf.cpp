#include <iostream>
#include <fstream>
#include <string>
#include "ConfigParser.hpp"

int main()
{
	try
	{
		ConfigParser parser;
		Config config = parser.parse("config/default.conf");

		std::cout << config << std::endl;
	}
	catch (const std::exception& e)
	{
		std::cerr << "Error: " << e.what() << std::endl;
		return 1;
	}
	return 0;
}
