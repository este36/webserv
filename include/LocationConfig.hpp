#ifndef LOCATIONCONFIG_HPP
#define LOCATIONCONFIG_HPP

#include <string>
#include <vector>
#include <map>

struct LocationConfig
{
	LocationConfig	();
	~LocationConfig	();

	std::string							path; 					// comment: Le chemin de la location (ex: /cgi-bin/)
	std::string							root;					// comment: Le répertoire racine pour cette location (ex: /var/www/html)
	std::string							index;
	std::string							upload_store;
	std::string							redirect_url;
	int									redirect_code;
	bool								is_redirect; // si la location possède un 'return'
	bool								auto_index;
	
	std::map<int, std::string>			error_pages;
	std::vector<std::string> 			accepts_methods;
	std::map<std::string, std::string>	cgis;
};


#endif //LOCATIONCONFIG_HPP
