const button = document.getElementById("test-delete"); // on récupère le bouton
const result = document.getElementById("result"); // on récupère la zone de résultat

button.addEventListener("click", async function() { // au moment du click
    result.textContent = "Envoi..."; // message d'attente
    try {
        const res = await fetch("../cgi-bin/python-test.py", { // on envoie une requête DELETE au CGI
            method: "DELETE"
        });
        const text = await res.text(); // on lit la réponse
        result.textContent = "STATUS: " + res.status + "\n\n" + text; // on affiche code HTTP + corps
    } catch (err) { // si erreur réseau
        result.textContent = "ERROR: " + err;
    }
});