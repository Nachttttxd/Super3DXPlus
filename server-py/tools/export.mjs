// Makes the Python server's copies of what the Worker's sources define: the admin page's files (admin/), the game's name characters
// (namedb.json) and the tables (schema.sql). Run from server-py/ after changing ../server:  node tools/export.mjs
import fs from "fs";
import path from "path";
import { fileURLToPath, pathToFileURL } from "url";
const here = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const src = path.join(here, "..", "server", "src");
const imp = (f) => import(pathToFileURL(path.join(src, f)).href);
const { PAGE, SCRIPT, STYLE } = await imp("adminpage.js");
const { CARS } = await imp("cars.js");
const { NAMEDB } = await imp("namedb.js");
fs.mkdirSync(path.join(here, "admin"), { recursive: true });
fs.writeFileSync(path.join(here, "admin", "index.html"), PAGE);
fs.writeFileSync(path.join(here, "admin", "app.js"), SCRIPT.replace("/*CARS*/[]", JSON.stringify(CARS)));
fs.writeFileSync(path.join(here, "admin", "app.css"), STYLE);
fs.writeFileSync(path.join(here, "namedb.json"), JSON.stringify(NAMEDB));
fs.copyFileSync(path.join(here, "..", "server", "schema.sql"), path.join(here, "schema.sql"));
console.log("exported: admin/, namedb.json, schema.sql");
