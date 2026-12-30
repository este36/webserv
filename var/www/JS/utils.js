// Fonction utilitaire pour faire une requête et afficher status + headers + body
async function runTest(url, options, resultElement) {
    resultElement.textContent = "Envoi...";
    try {
        const res = await fetch(url, options);
        const text = await res.text();
        let headers = "";
        res.headers.forEach((value, name) => {
            headers += name + ": " + value + "\n";
        });
        resultElement.textContent =
            "STATUS: " + res.status + "\n\n" +
            "HEADERS:\n" + (headers || "(vide)\n") + "\n" +
            "BODY:\n" + text;
    } catch (err) {
        resultElement.textContent = "ERROR: " + err;
    }
}