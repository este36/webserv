const btn404 = document.getElementById("test-404"); // bouton test 404
const btnCgi = document.getElementById("test-cgi"); // bouton test CGI
const btnAuto = document.getElementById("test-autoindex"); // bouton test autoindex
const result = document.getElementById("result"); // zone de résultat

// Test 404 : route qui n'existe pas
btn404.addEventListener("click", async function() {
    result.textContent = "Envoi...";
    try {
        const res = await fetch("no-existe-pas.html");
        const text = await res.text();
        result.textContent = "STATUS: " + res.status + "\n\n" + text;
    } catch (err) {
        result.textContent = "ERROR: " + err;
    }
});

// Test CGI : passage de paramètres dans l'URL
btnCgi.addEventListener("click", async function() {
    result.textContent = "Envoi...";
    try {
        const res = await fetch("cgi-bin/python-test.py?test=1&lang=fr");
        const text = await res.text();
        result.textContent = "STATUS: " + res.status + "\n\n" + text;
    } catch (err) {
        result.textContent = "ERROR: " + err;
    }
});

// Test autoindex : dossier sans index.html
btnAuto.addEventListener("click", async function() {
    result.textContent = "Envoi...";
    try {
        const res = await fetch("GET/");
        const text = await res.text();
        result.textContent = "STATUS: " + res.status + "\n\n" + text;
    } catch (err) {
        result.textContent = "ERROR: " + err;
    }
});