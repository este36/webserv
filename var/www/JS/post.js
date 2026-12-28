const form = document.getElementById("post-form"); // on récupère le formulaire
const result = document.getElementById("result"); // on récupère la zone de résultat

form.addEventListener("submit", async function(e) { // au moment de l'envoi du formulaire
    e.preventDefault(); // on empêche le rechargement de la page
    result.textContent = "Envoi..."; // on affiche un message d'attente
    try {
        const data = new URLSearchParams(new FormData(form)); // on récupère les champs (name=...&msg=...)
        const res = await fetch("../cgi-bin/python-test.py", { // on envoie un POST au CGI
            method: "POST",
            headers: { "Content-Type": "application/x-www-form-urlencoded" },
            body: data
        });
        const text = await res.text(); // on lit la réponse
        result.textContent = "STATUS: " + res.status + "\n\n" + text; // on affiche code HTTP + corps
    } catch (err) { // si erreur réseau
        result.textContent = "ERROR: " + err;
    }
});