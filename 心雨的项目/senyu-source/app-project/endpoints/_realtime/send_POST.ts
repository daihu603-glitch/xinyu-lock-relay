import { publish } from "@floot/realtime";
import { schema } from "./send_POST.schema";
import superjson from "superjson";

// The browser POSTs here and you publish server-side after authorizing the user.
//
// Security: this can publish to any of your app's channels, so authenticate the
// user and check they may publish to the channel before enabling. Ships disabled —
// add your check, then set AUTH_IMPLEMENTED to true.
const AUTH_IMPLEMENTED = false;

const json = (data: unknown, status = 200) =>
  new Response(superjson.stringify(data), {
    status,
    headers: { "Content-Type": "application/json" },
  });

export async function handle(request: Request) {
  const input = schema.parse(superjson.parse(await request.text()));
  // The client batches: a request carries one message or several (in order).
  const messages = "messages" in input ? input.messages : [input];

  // Check EVERY message's channel, not just the first:
  // const session = await getServerSession(request);
  // if (!session || !messages.every((m) => userMayPublishTo(session, m.channel))) {
  //   return json({ error: "Unauthorized" }, 401);
  // }
  if (!AUTH_IMPLEMENTED) {
    return json(
      { error: "realtime send is disabled until you add an auth check in _realtime/send (see the comment)" },
      501,
    );
  }

  // Publish in order within each channel (subscribers see them in send order);
  // different channels go out in parallel.
  const byChannel = new Map<string, unknown[]>();
  for (const m of messages) {
    const list = byChannel.get(m.channel) ?? [];
    list.push(m.data);
    byChannel.set(m.channel, list);
  }
  let delivered = 0;
  const failures: string[] = [];
  await Promise.all(
    Array.from(byChannel, async ([channel, datas]) => {
      for (const data of datas) {
        const result = await publish(channel, data);
        if (result.ok) delivered += result.delivered;
        else failures.push(result.error.message);
      }
    }),
  );
  if (failures.length > 0) {
    return json({ error: failures[0] }, 500);
  }
  return json({ ok: true, delivered });
}
