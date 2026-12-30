const form = document.getElementById("post-form"); // POST form
const result = document.getElementById("result"); // result box

form.addEventListener("submit", function(e) { // on form submit
    e.preventDefault(); // prevent page reload
    const data = new URLSearchParams(new FormData(form)); // build form body
    runTest("../cgi-bin/python-test.py", { // send POST to CGI
        method: "POST",
        headers: { "Content-Type": "application/x-www-form-urlencoded" },
        body: data
    }, result);
});