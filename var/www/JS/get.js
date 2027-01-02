const button = document.getElementById("test-get"); // get test button
const result = document.getElementById("result"); // result box

button.addEventListener("click", function() { // on click
    runTest("../cgi-bin/python-test.py?foo=bar", {}, result); // GET with query string
});