// A minimal Vercel serverless function (no framework needed -- Vercel auto-detects any api/*.js
// file as its own endpoint) that stores one chat message from the AiChat Pico gadget's Gemini
// chat firmware (firmware/gemini/log_client.c) into Postgres, so a conversation survives the
// board losing power. No viewer UI by design (not requested) -- just a durable log table.
const { Pool } = require("pg");

let pool;
function getPool() {
  if (!pool) {
    pool = new Pool({ connectionString: process.env.DATABASE_URL, max: 1 });
  }
  return pool;
}

module.exports = async (req, res) => {
  if (req.method !== "POST") {
    res.status(405).json({ error: "POST only" });
    return;
  }
  if (req.headers["x-log-token"] !== process.env.LOG_TOKEN) {
    res.status(401).json({ error: "missing or invalid X-Log-Token header" });
    return;
  }

  const { role, text } = req.body || {};
  if (typeof role !== "string" || typeof text !== "string" || !role || !text) {
    res.status(400).json({ error: "body must be {\"role\": string, \"text\": string}" });
    return;
  }
  if (role !== "user" && role !== "ai") {
    res.status(400).json({ error: "role must be \"user\" or \"ai\"" });
    return;
  }

  try {
    await getPool().query(
      "insert into pico_chat_log (role, text) values ($1, $2)",
      [role, text]
    );
    res.status(200).json({ ok: true });
  } catch (err) {
    console.error("log insert failed:", err);
    res.status(500).json({ error: "database write failed" });
  }
};
