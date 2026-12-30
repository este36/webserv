const button = document.getElementById("test-delete"); // delete test button
const result = document.getElementById("result"); // result box

button.addEventListener("click", function() { // on click
    runTest("../cgi-bin/python-test.py", { method: "DELETE" }, result); // DELETE request
});