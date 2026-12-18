/**
 * Lets Node load the web's components: a CSS module imported by one (`import styles from "./x.module.css"`) gives each
 * class its own name. Import it before any component.
 */
import Module from "node:module";

const loaders = (Module as unknown as { _extensions: Record<string, (m: { exports: unknown }) => void> })._extensions;
loaders[".css"] = (m) => {
  const names = new Proxy({}, { get: (_, k) => String(k) });
  m.exports = { __esModule: true, default: names };
};
