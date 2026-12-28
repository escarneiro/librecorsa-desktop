/**
 * Keeps the contexts that a module makes for itself alone, for a reference tool to give them a value: import it before
 * the module. `capturedContext("fuelPerLapKg")` is the one whose default has that field.
 */
import React from "react";

const made: React.Context<unknown>[] = [];
const defaults: unknown[] = [];
const create = React.createContext;
(React as { createContext: unknown }).createContext = <T,>(value: T) => {
  const context = create(value);
  made.push(context as React.Context<unknown>);
  defaults.push(value);
  return context;
};

export function capturedContext<T>(field: string): React.Context<T> {
  const at = defaults.findIndex((d) => typeof d === "object" && d !== null && field in d);
  if (at < 0) throw new Error(`no context with ${field}`);
  return made[at] as React.Context<T>;
}
