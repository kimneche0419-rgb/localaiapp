import { Pool, type QueryResultRow } from "@neondatabase/serverless";

let pool: Pool | null = null;

function getPool(): Pool {
  if (!pool) {
    if (!process.env.DATABASE_URL) throw new Error("DATABASE_URL is not set");
    pool = new Pool({ connectionString: process.env.DATABASE_URL });
  }
  return pool;
}

/** Thin parameterized-query helper over the Neon serverless driver. Never build SQL by string
 * concatenation -- always pass values through `params` so they're sent as bind parameters. */
export async function query<T extends QueryResultRow = QueryResultRow>(
  text: string,
  params: unknown[] = []
): Promise<{ rows: T[] }> {
  const result = await getPool().query<T>(text, params);
  return { rows: result.rows };
}
