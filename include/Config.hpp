#ifndef CONFIG_HPP
#define CONFIG_HPP

#include <vector>
#include "ServerConfig.hpp"

struct Config
{
	std::vector<ServerConfig> servers;
};

// json representation for debug purposes
std::ostream& operator<<(std::ostream& out, const Config& config);

#endif //CONFIG_HPP
