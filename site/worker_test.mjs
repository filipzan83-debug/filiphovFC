// node site/worker_test.mjs
import assert from "node:assert";
import worker, { makeKey } from "./worker.js";

const env = { SECRET: "testsecret0123456789testsecret0123456789", DOWNLOAD_URL: "https://example.com/filiphov.fc.geode" };
let now = 1_800_000_000_000;
Date.now = () => now;
const call = (path, method = "GET") => worker.fetch(new Request("https://x" + path, { method }), env);

const page = await (await call("/")).text();
assert(page.includes(env.DOWNLOAD_URL) && !page.includes("ganrbx"));
new Function(page.split("<script>")[1].split("</script>")[0]);  // the page script parses

const { token } = await (await call("/start", "POST")).json();
assert.equal((await call("/key?token=" + token)).status, 425);
assert.equal((await call("/key?token=" + token.replace(/^\d+/, "1"))).status, 400);
now += 180_000;
const first = await (await call("/key?token=" + token)).json();
assert.equal(first.key.length, 22);
assert.equal(first.expires, 1_800_000_000 + 180 + 86400);
now += 3_600_000;
assert.equal((await (await call("/key?token=" + token)).json()).key, first.key);
now += 86_400_000;
assert.equal((await call("/key?token=" + token)).status, 410);

// The same vector is checked by test/key_test.cpp.
assert.equal(await makeKey(env.SECRET, 1_800_086_580, "Ab2!"), "Be#TBGAb2!Gd+9ZVHz&EmP");
console.log("worker tests passed");
