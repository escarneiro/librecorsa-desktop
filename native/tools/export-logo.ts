/**
 * Writes the LibreCorsa logo as the web draws it on dark ground (src/components/ui/LibreCorsaLogo.tsx), for the native
 * interface: the emblem from the web's own component, full detail, and the wordmark from its outlines in the
 * "on-dark" tone's colours (LIBRE chalk, CORSA volt). Run from the repository's root:
 *
 *   npx tsx native/tools/export-logo.ts
 *
 * The files are made, not edited: change the web's logo and run this again.
 */
import { mkdirSync, writeFileSync } from "node:fs";
import path from "node:path";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { LibreCorsaMark } from "../../src/components/ui/LibreCorsaLogo";
import { WORDMARK } from "../../src/components/ui/logo/geometry";

const out = path.join(__dirname, "../app/qml/ui/logo");
mkdirSync(out, { recursive: true });

const note = "<!-- Made by native/tools/export-logo.ts from the web's logo: don't change it by hand -->\n";

// The emblem: the component's own SVG, without its classes and ARIA (a file needs neither)
const mark = renderToStaticMarkup(React.createElement(LibreCorsaMark, { detail: "full", title: "", className: "" }))
  .replace(/ class="[^"]*"/g, "")
  .replace(/ aria-hidden="true"/g, "");
writeFileSync(path.join(out, "mark.svg"), note + mark + "\n");

// The wordmark: one em tall, as wide as its outlines
const word =
  `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${WORDMARK.width} ${WORDMARK.em}">` +
  `<path d="${WORDMARK.libre}" fill="#f5f7fa"/>` +
  `<path d="${WORDMARK.corsa}" fill="#ccff00"/>` +
  `</svg>`;
writeFileSync(path.join(out, "wordmark.svg"), note + word + "\n");

console.log(`mark.svg and wordmark.svg written to ${path.relative(process.cwd(), out)} (wordmark ${WORDMARK.width} by ${WORDMARK.em})`);
