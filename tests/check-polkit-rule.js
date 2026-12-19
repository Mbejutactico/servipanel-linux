// Ejecuta la regla de polkit generada con un polkit simulado y comprueba qué permite.
// Uso: servipanel polkit-rule | node tests/check-polkit-rule.js USUARIO UNIDAD_INCLUIDA
const fs = require("fs");
const [user, unit] = process.argv.slice(2);
const code = fs.readFileSync(0, "utf8");
let rule = null;
const polkit = { Result: { YES: "yes", NO: "no", NOT_HANDLED: "not-handled" }, addRule: (f) => { rule = f; } };
new Function("polkit", code)(polkit);
if (!rule) { console.error("La regla no llamó a polkit.addRule"); process.exit(1); }

const ask = (id, details, subj) => rule(
  { id, lookup: (k) => details[k] },
  Object.assign({ user, local: true, active: true }, subj));
const cases = [
  ["start del servicio, sesión local activa", ask("org.freedesktop.systemd1.manage-units", { unit, verb: "start" }), "yes"],
  ["stop", ask("org.freedesktop.systemd1.manage-units", { unit, verb: "stop" }), "yes"],
  ["restart", ask("org.freedesktop.systemd1.manage-units", { unit, verb: "restart" }), "yes"],
  ["reload no está permitido", ask("org.freedesktop.systemd1.manage-units", { unit, verb: "reload" }), "not-handled"],
  ["otro servicio", ask("org.freedesktop.systemd1.manage-units", { unit: "sshd.service", verb: "start" }), "not-handled"],
  ["habilitar al inicio sigue pidiendo contraseña", ask("org.freedesktop.systemd1.manage-unit-files", { unit, verb: "enable" }), "not-handled"],
  ["otro usuario", ask("org.freedesktop.systemd1.manage-units", { unit, verb: "start" }, { user: "otro" }), "not-handled"],
  ["sesión remota (SSH)", ask("org.freedesktop.systemd1.manage-units", { unit, verb: "start" }, { local: false }), "not-handled"],
  ["sesión inactiva", ask("org.freedesktop.systemd1.manage-units", { unit, verb: "start" }, { active: false }), "not-handled"],
];
let fail = 0;
for (const [name, got, want] of cases) {
  const ok = got === want;
  if (!ok) fail++;
  console.log(`${ok ? "OK   " : "FALLA"} ${name}: ${got}`);
}
process.exit(fail ? 1 : 0);
