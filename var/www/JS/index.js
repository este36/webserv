const result = document.getElementById("result"); // result box

// 1. Test 404: non-existent route
document.getElementById("test-404").addEventListener("click", function() {
    runTest("no-existe-pas.html", {}, result);
});

// 2. Test CGI: query string
document.getElementById("test-cgi").addEventListener("click", function() {
    runTest("cgi-bin/python-test.py?test=1&lang=fr", {}, result);
});

// 3. Test Autoindex: folder without index.html
document.getElementById("test-autoindex").addEventListener("click", async function() {
    result.textContent = "Loading...";
    try {
        const res = await fetch("GET/");
        const text = await res.text();
        result.textContent =
            "STATUS: " + res.status + "\n\n" +
            "Autoindex test: directory listing generated (" + text.length + " bytes).\n" +
            "Opening listing in a new tab...";
        if (res.status === 200) {
            const blob = new Blob([text], { type: "text/html" });
            window.open(URL.createObjectURL(blob), "_blank");
        }
    } catch (err) {
        result.textContent = "ERROR: " + err;
    }
});

// 4. Test disallowed method (PUT): should return 405 or 501
document.getElementById("test-put").addEventListener("click", function() {
    runTest("index.html", { method: "PUT" }, result);
});

// 5. Test Path Traversal: should be blocked (400, 403 or 404)
document.getElementById("test-traversal").addEventListener("click", function() {
    runTest("..%2F..%2Fetc%2Fpasswd", {}, result);
});