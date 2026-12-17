#!/usr/bin/env python3
import sys

# line blanche obligatoire (\r\n\r\n)
sys.stdout.write("Content-Type: text/html\r\n\r\n")

sys.stdout.write("<html><body><h1>Salut depuis Python CGI!</h1></body></html>\n")
