import { z } from "zod";
import superjson from "superjson";

const message = z.object({
  channel: z.string(),
  data: z.unknown(),
});

// One message, or a batch: RealtimeClient.send() puts everything sent within
// 50 ms (or while a send request is in flight) into one request.
export const MAX_SEND_BATCH = 50;
export const schema = z.union([
  message,
  z.object({ messages: z.array(message).min(1).max(MAX_SEND_BATCH) }),
]);

export type InputType = z.infer<typeof schema>;

export type OutputType = { ok: true; delivered: number } | { error: string };

export const postRealtimeSend = async (
  body: InputType,
  init?: RequestInit,
): Promise<OutputType> => {
  const validatedInput = schema.parse(body);
  const result = await fetch(`/_api/_realtime/send`, {
    method: "POST",
    body: superjson.stringify(validatedInput),
    ...init,
    headers: { "Content-Type": "application/json", ...(init?.headers ?? {}) },
  });
  return superjson.parse<OutputType>(await result.text());
};
