import { redirect } from "next/navigation";
import { supabaseForUser } from "@/lib/supabase/server";

export default async function Home() {
  const supabase = await supabaseForUser();
  const {
    data: { user },
  } = await supabase.auth.getUser();
  redirect(user ? "/connect/google" : "/login");
}
