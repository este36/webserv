#!/usr/bin/env python3
import os
print("Content-Type: text/plain")
print()
print("METHOD=" + os.environ.get('REQUEST_METHOD', ''))
print("CONTENT_TYPE=" + os.environ.get('CONTENT_TYPE', ''))
print("CONTENT_LENGTH=" + os.environ.get('CONTENT_LENGTH', ''))
print("QUERY_STRING=" + os.environ.get('QUERY_STRING', ''))	