#define DEFAULT_SERVER 8080
#define SIZE_MAX std::numeric_limits<size_t>::max()

#include "ConfigParser.hpp"
#include <stdexcept>							//comment: only for rutine_error, for the moment, mybe I will change later
#include <limits>

ConfigParser::ConfigParser()
{}

ConfigParser::~ConfigParser()
{}

static bool isDelimiter(char c)
{
    return (std::isspace(static_cast<unsigned char>(c))
        	|| c == '#' || c == '{' || c == '}' || c == ';');

}


//Internal tool to split text into words
std::vector<std::string> ConfigParser::_tokenizer(const std::string &content)
{

	std::vector<std::string> 	token;
	size_t 						i = 0;


	while (i < content.length())
	{

		if (std::isspace(static_cast<unsigned char>(content[i]))) 			//comment: ignore spaces
			i++;

		else if (content[i] == '#')
		{
			while (i < content.length() && content[i] != '\n')
				i++;														//comment: I jump the comment line.
		}
		else if (content[i] == '{' || content[i] == '}' || content[i] == ';')
		{
			token.push_back(std::string(1, content[i]));

			i++;
		}
		else
		{
			size_t start = i;

			while (i < content.length() && !isDelimiter(content[i]))
				i++;

			token.push_back(content.substr(start, i - start));
		}
	}

	return token;
}


//On controle si le string est vide, et si il a des caratères alphanumeriques.
//Om accepte . - et _ des chifres et lettres  
bool ConfigParser::_controlSpaceAndAlphanumeric(const std::string &name)
{
    if (name.empty())
        return true;
	else if (name == "localhost")
		return false;

    for (size_t i = 0; i < name.size(); i++) 					//comment: On accepte "isalnum" et seulement "." "_" et "-"
    {
		if (!std::isalnum(static_cast<unsigned char>(name[i])) 
			&& name[i] != '.' && name[i] != '-' && name[i] != '_')
			return (true);
	}
    return false;
}


//Controler le client_max_body_size : nombre + suffixe optionnel (k, m, g)
static size_t parse_client_max_body_size(const std::string &value)
{
	if (value.empty())
		throw std::runtime_error("client_max_body_size: empty value");

	size_t			number		= 0;
	size_t			i 			= 0;
	size_t			multiplier 	= 1;
	std::string		suffix 		= "";

	while (i < value.size() && std::isdigit(static_cast<unsigned char>(value[i])))	//comment: lire les chiffres
	{
		if (number > (SIZE_MAX / 10) || (number * 10 + (value[i] - '0')) < number)	//comment: deux controles ... "si jamais xD"
			throw std::runtime_error("client_max_body_size: value too large");		//comment: si number depase size_max/10, ça veut dire qu'il va avoir overflow (si on fait *10 après)
		number = number * 10 + (value[i] - '0');
		i++;
	}

	if (i == 0)
		throw std::runtime_error("client_max_body_size: must start with a digit");

	if (i < value.size())
	{
		suffix = value.substr(i);
		if (suffix == "k" || suffix == "K")
			multiplier = 1024;
		else if (suffix == "m" || suffix == "M")
			multiplier = 1024 * 1024;
		else if (suffix == "g" || suffix == "G")
			multiplier = 1024 * 1024 * 1024;
		else
			throw std::runtime_error("client_max_body_size: invalid suffix");
	}

	if (number > SIZE_MAX / multiplier)											//comment: MAX/multipler est superior a number, pas de soucis, par contre...
		throw std::runtime_error("client_max_body_size: value too large");

	number *= multiplier;

	if (number == 0)
		throw std::runtime_error("client_max_body_size: must be > 0");

	return number;
}

//Controler sans atoi pour eviter debordement ou error et avoir comme retour "0" de la part d'atoi
static bool isValidErrorCode(const std::string &code)
{
    int value = 0;

    if (code.empty())
        return false;
    for (size_t i = 0; i < code.size(); ++i)
    {
        if (!std::isdigit(static_cast<unsigned char>(code[i])))
            return false;
        value = value * 10 + (code[i] - '0');
        if (value > 599)
            return false;
    }
    return (value >= 300);
}


//Controler le std::map avec son key and value
//controler au minimum 2 argument, qui ne se repetent pas.
//ça doit commencer par "/" et avoir quelque chose après
//le code d'error doit etre entre 300 et 599
static void ControlErrorPage(const std::vector<std::string> &tokens, size_t &i, std::map<int, std::string> &error_pages)
{
	std::vector<std::string>		args;
	std::map<int, std::string>		pending;

	++i;																//comment: je saute "error_page".
	
	while (i < tokens.size() && tokens[i] != ";")
	{
		args.push_back(tokens[i]);
		++i;
	}
	
	if (args.size() < 2 || i == tokens.size())							//comment: au minimum 2 arguments.
		throw std::runtime_error("Invalid error_page arguments");	
	
	const std::string &destination = args.back();
	
	if (destination[0] != '/' || destination[1] == '\0')				//comment: la route doit commencer par "/" et il doit avoir quelque chose après.
		throw std::runtime_error("Invalid error_page destination");	
	
	for (size_t j = 0; j < args.size() - 1; ++j)
	{
	    if (!isValidErrorCode(args[j]))
	    {
			throw std::runtime_error("Invalid HTTP error code");		//comment: control de code error entre 300 et 599, et si c'est une chiffre valide.
		}
		int	code = std::atoi(args[j].c_str());
	    
		if (error_pages.count(code) || pending.count(code))				//comment: control de repetition dans la même ligne ou dans une autre "error_page" suivant.
	    {
			throw std::runtime_error("Duplicate error_page code");
		}

		pending[code] = destination;
	}

	error_pages.insert(pending.begin(), pending.end());
	i++; 																//comment: sauter dernière ";"
}


//pasage d'information vers les servers (vector avec tous les servers)
void ConfigParser::_parseServer(size_t &i, std::vector<std::string> &token, Config &config)
{
	size_t 			listen_control 					= 0;
	size_t			server_name_control 			= 0;
	size_t			client_max_body_size_control 	= 0;

	ServerConfig 	server;
	i += 2;														//comment: sauter le mot "server" et "{"

	while(i < token.size() && token[i] != "}")
	{
		if (token[i] == "listen")
		{
			listen_control++;
			server.port = atoi(token[++i].c_str());
			i++;												//comment: sauter ";"
		}
		else if (token[i] == "server_name")
		{
			server_name_control++;
			server.server_name = token[++i];
			if (ConfigParser::_controlSpaceAndAlphanumeric(token[i]))
				throw std::runtime_error("Server name not accepted");
			i++;												//comment: sauter ";"
		}
		else if (token[i] == "location")
			_parseLocation(i, token, server);
		else if (token[i] == "error_page")
			ControlErrorPage(token, i, server.error_pages);	//comment: control de "error_pages", pour tout le serveur
		else if (token[i] == "client_max_body_size")
		{
			client_max_body_size_control++;
			if (client_max_body_size_control > 1)
				throw std::runtime_error("Only one client_max_body_size per server");
			i++;

			if (i + 1 >= token.size() || token[i + 1] != ";")	//comment: si après il n'y a pas de ";" = Error.
    			throw std::runtime_error("Invalid client_max_body_size syntax, only one numeric parameter, ex: 100k");

			server.client_max_body_size = parse_client_max_body_size(token[i]);
			i++; // comment: sauter ";"
		}
		else
			i++;
	}

	if (listen_control > 1)
		throw std::runtime_error("Only one port per server");
	else if (listen_control == 0)
		server.port = DEFAULT_SERVER;

	if (server_name_control > 1)
		throw std::runtime_error("Only one server name is accepted");

	i++;														//comment: sauter "}"	
	config.servers.push_back(server);
}

//On controle le format du root.
//Il doit commencer forcement soit / (absolut path) soit ./ (relative path) ../ et avoir quelque chose après.
//Si tout va bien, return FALSE
bool ConfigParser::_rootFormatControl(const std::string &root)
{
	if (root.empty())
		return true;

	size_t i = 0;
	
	if (root[i] == '.')
	{
		i++;

		if (root[i] == '.')
		{
			if (root[++i] == '/' && root[++i] != '\0')
				return false;
			else
				return true;
		}
		else if (root[i] == '/' && root[++i] != '\0')
			return false;

	}
	else if (root[i] == '/' && root[++i] != '\0')
		return false;

	return true;
}

//Controler si les methods se répetent:
//Seulement une directive error exemple:  GET GET POST.
//Au minimum une directive, au maximum trois.
//Les seules directives acceptées sont: GET, POST et DELETE.
static void control_of_repeated_methods(std::vector<std::string> &methods)
{
	size_t control_GET = 0;
	size_t control_POST = 0;
	size_t control_DELETE = 0;

	size_t i = 0;
	while (i < methods.size())
	{
		if (methods[i] == "GET")
			control_GET++;
		else if (methods[i] == "POST")
			control_POST++;
		else if (methods[i] == "DELETE")
			control_DELETE++;
		else
			throw std::runtime_error("Invalid HTTP method");
		
		i++;
	}
	if (control_GET > 1 || control_POST > 1 || control_DELETE > 1)
    	throw std::runtime_error("Duplicate HTTP method");

	if (control_GET + control_POST + control_DELETE < 1)
    	throw std::runtime_error("At least one HTTP method is required");

}

static bool isValidUrlChar(char c, bool executable)
{
	if (std::isalnum(static_cast<unsigned char>(c))
		|| c == '-' || c == '_' || c == '.'
		|| c == '/')
		return true;

	if (!executable
		&& (c == '~' || c == '?' || c == '&'
		|| c == '=' || c == '%' || c == '#'
		|| c == '+' || c == ':' || c == '@'))
		return true;

	return false;
}

static bool isValidReturnUrl(const std::string &url)
{
	if (url.empty())
		return false;

	size_t start = 0;

	if (url.compare(0, 7, "http://") == 0)
		start = 7;
	else if (url.compare(0, 8, "https://") == 0)
		start = 8;
	else if (url[0] == '/')
		start = 1;

	if (start > 0 && start == url.size())
		return false;

	for (size_t i = start; i < url.size(); ++i)
	{
		if (!isValidUrlChar(url[i], false))
			return false;
	}	
	return true;
}

//Control de code pour return:
//numbre entre 300 et 599.
//seulement des chiffres
//il doit pas être vide
static int parseReturnCode(const std::string &value)
{
    int code = 0;

    if (value.empty())
        throw std::runtime_error("return: empty HTTP code");

    for (size_t i = 0; i < value.size(); i++)
    {
        if (!std::isdigit(static_cast<unsigned char>(value[i])))
            throw std::runtime_error("return: invalid HTTP code");

        code = code * 10 + (value[i] - '0');

        if (code > 599)
            throw std::runtime_error("return: invalid HTTP code");
    }

    if (code < 300)
        throw std::runtime_error("return: invalid HTTP code");

    return code;
}

//control return:
//au maximum 2 parametres, au minimum 1 parametre, pas vide, code entre 300 et 599, httml doit commencer par "/"
static void control_return(const std::vector<std::string> &tokens, size_t &i, LocationConfig &location)
{
	std::vector<std::string> args;

	i++;

	while (i < tokens.size() && tokens[i] != ";")
	{
		args.push_back(tokens[i]);
		i++;
	}

	if (args.empty() || args.size() > 2 || i == tokens.size())
		throw std::runtime_error("Invalid return arguments");

	bool has_url = (args.size() == 2 || !std::isdigit(static_cast<unsigned char>(args[0][0])));

	if (args.size() == 1 && !has_url)
		location.redirect_code = parseReturnCode(args[0]);
	else if (args.size() == 2)
		location.redirect_code = parseReturnCode(args[0]);	
	if (has_url)
	{
		const std::string &url = args.back();	//comment: control empy args, que n'aille seulement "/"... bref, le reste
	    if (!isValidReturnUrl(url))
			throw std::runtime_error("Invalid returns url");
		location.redirect_url = url;
	}

	i++;
}

void ConfigParser::_parseLocation(size_t &i, std::vector<std::string> &token, ServerConfig &server)
{
	LocationConfig 		location;
	size_t				root_control 				= 0;
	size_t				index_control				= 0;
	size_t				auto_index_control 			= 0;
	size_t				allow_method_control 		= 0;
	size_t				return_control 				= 0;
	size_t				upload_store_control 		= 0;

	location.path = token[i+1];
	if (location.path.empty() || location.path[0] != '/')
		throw std::runtime_error("Location path must start with '/'");

	i += 2;														//comment: sauter "\" et "{"

	while(i < token.size() && token[i] != "}")
	{
		if (token[i] == "root")
		{
			root_control++;
			if (root_control > 1)
				throw std::runtime_error("Only one root directive is accepted");

			location.root = token[++i];
			if (ConfigParser::_rootFormatControl(token [i]))
				throw std::runtime_error("Location path isn't valid");
			i++;												//comment: sauter ";"
		}
		else if (token[i] == "index")
		{
			index_control++;
			if (index_control > 1)
				throw std::runtime_error("Only one index directive is accepted");

			location.index = token[++i];
			i++;												//comment: sauter ";"
		}
		else if (token[i] == "autoindex")
		{
			auto_index_control++;
			if (auto_index_control > 1)
				throw std::runtime_error("Only one auto_index directive is accepted");

			if (token[++i] == "on")
				location.auto_index = true;
			else if (token[i] == "off")
				location.auto_index = false;
			else
				throw std::runtime_error("Autoindex only accepts the on or off options");
	
			i++;
		}
		else if (token[i] == "allow_methods")
		{
		    allow_method_control++;
		
			if (allow_method_control > 1)
				throw std::runtime_error("Only one allow_methods directive accepted");
		
			i++;
		
			while (i < token.size() && token[i] != ";")
			{
				location.accepts_methods.push_back(token[i]);
				i++;
			}
		
			if (location.accepts_methods.empty())
				throw std::runtime_error("At least one method is required");

			control_of_repeated_methods(location.accepts_methods);

			i++;
		}
		else if (token[i] == "error_page")
			ControlErrorPage(token, i, location.error_pages);
		else if (token[i] == "return")
		{
			return_control++;
			if (return_control > 1)
				throw std::runtime_error("Only one return directive is accepted");

			control_return(token, i, location);
			location.is_redirect = true;
		}
		else if (token[i] == "upload_store")
		{
			upload_store_control++;
			if (upload_store_control > 1)
				throw std::runtime_error("Only one upload_store directive is accepted");

			i++;
			if (ConfigParser::_rootFormatControl(token[i]))		//comment: j'utilise la même fonction que root vu que c'est la même chose à valider
				throw std::runtime_error("Invalid upload_sotre path");
			
			location.upload_store = token[i];
			i++;
		}
		else if (token[i] == "cgi")
		{
			i++; //comment: avanzar a la extensión
			
			if (token[i].empty() || (token[i][0] != '.'))		//comment: l'extension commence par ".", avec quelque chose
				throw std::runtime_error("CGI extension must start with '.'");
			else if (token[i].size() < 2)
				throw std::runtime_error("CGI extension must need the \"type\" of external lenguage");

			std::string ext = token[i];
			i++;
			
			if (ConfigParser::_rootFormatControl(token[i])) 	//comment: path absolut ou relative, le même que pour root.
				throw std::runtime_error("CGI, invalid executable path");
			for (size_t j = 0; j < token[i].size(); j++)
			{
				if (!isValidUrlChar(token[i][j], true))
					throw std::runtime_error("CGI, invalid caracter for url direction");
			}
			
			std::string exec_path = token[i];
			
			i++;												//comment: avancer vers ";"
			if (i >= token.size() || token[i] != ";")
				throw std::runtime_error("CGI, missing \";\"");

			if (location.cgis.count(ext))						//comment: verifier qu'il n'y a pas une autre extention avec le même cgi
				throw std::runtime_error("CGI, duplicate extension");
			
			location.cgis[ext] = exec_path;
			i++;												//sauter ";"
		}
		else
			i++;
	}
	i++;														//comment: sauter dernière "}"
	
	server.location.push_back(location);
}


//comment: -----------------------------------------------------					PUBLIC METOHDS

//parse obtien "path/name.conf" pour commencer avec la parsing
Config ConfigParser::parse(const std::string &file_name)
{
	std::ifstream file(file_name.c_str());

	if (!file.is_open())												//comment: opening file
		throw std::runtime_error("Can't open config file");

	std::string content;
	std::string line;

	while (std::getline(file, line))									//comment: saving file
		content+= line + '\n';
		
	file.close();
		
	Config config;

	std::vector<std::string> tokens = _tokenizer(content);				//comment: tokenizing data
	
	if (!ConfigParser::_controlParserTokens(tokens))
		throw std::runtime_error("Invalid configuration structure");	//comment: validation data

	size_t i = 0;
	while (i < tokens.size())
	{
		if (tokens[i] == "server")
			_parseServer(i, tokens, config);
		else
			i++;
	}

	return config;
}

std::ostream& operator<<(std::ostream& out, const Config& config)
{
	out << "[";
	for (std::vector<ServerConfig>::const_iterator it = config.servers.begin(); it != config.servers.end(); ++it)
	{
		out << *it;
		if (it + 1 != config.servers.end())
			out << ",";
	}
	out << "]";
	return out;
}
