const button = document.getElementById("test-get");
const result = document.getElementById("result");

button.addEventListener("click", async function() {
    result.textContent = "Cargando...";
    try {
        const res = await fetch("../cgi-bin/python-test.py?foo=bar");
        const text = await res.text();
        result.textContent = "STATUS: " + res.status + "\n\n" + text;
    } catch (err) {
        result.textContent = "ERROR: " + err;
    }
});