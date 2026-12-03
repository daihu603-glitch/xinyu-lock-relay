import { z } from "zod";
import superjson from "superjson";

export const schema = z.object({});

export type InputType = z.infer<typeof schema>;

// status is set on a failed request: RealtimeClient retries a 401/403 (signed
// out) slowly instead of in a loop, so keep returning one of those for that case.
export type OutputType =
  | { token: string; wssEndpoint: string; userId: string }
  | { error: string; status?: number };

export const postRealtimeToken = async (
  body: InputType = {},
  init?: RequestInit,
): Promise<OutputType> => {
  const validatedInput = schema.parse(body);
  const result = await fetch(`/_api/_realtime/token`, {
    method: "POST",
    body: superjson.stringify(validatedInput),
    ...init,
    headers: { "Content-Type": "application/json", ...(init?.headers ?? {}) },
  });
  const text = await result.text();
  if (!result.ok) {
    let message = "HTTP " + result.status;
    try {
      const parsed = superjson.parse<{ error?: unknown }>(text);
      if (parsed && typeof parsed.error === "string") message = parsed.error;
    } catch {}
    return { error: message, status: result.status };
  }
  return superjson.parse<OutputType>(text);
};
