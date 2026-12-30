const result = document.getElementById("result"); // zone de résultat

// 1. Test 404 : route inexistante
document.getElementById("test-404").addEventListener("click", function() {
    runTest("no-existe-pas.html", {}, result);
});

// 2. Test CGI : query string
document.getElementById("test-cgi").addEventListener("click", function() {
    runTest("cgi-bin/python-test.py?test=1&lang=fr", {}, result);
});

// 3. Test Autoindex : dossier sans index.html
document.getElementById("test-autoindex").addEventListener("click", function() {
    runTest("GET/", {}, result);
});

// 4. Test méthode non autorisée (PUT) : doit donner 405 ou 501
document.getElementById("test-put").addEventListener("click", function() {
    runTest("index.html", { method: "PUT" }, result);
});

// 5. Test Path Traversal : doit être bloqué (400, 403 ou 404)
document.getElementById("test-traversal").addEventListener("click", function() {
    runTest("..%2F..%2Fetc%2Fpasswd", {}, result);
});