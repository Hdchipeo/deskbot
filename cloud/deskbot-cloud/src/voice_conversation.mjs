export const MAX_CUSTOM_PROMPT_CHARS = 500;

export function sanitizeCustomPrompt(raw) {
  if (typeof raw !== "string") return "";
  return raw
    .replace(/[\x00-\x09\x0b-\x1f\x7f]/g, "")
    .trim()
    .slice(0, MAX_CUSTOM_PROMPT_CHARS);
}
