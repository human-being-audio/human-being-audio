import { track } from "@vercel/analytics/server";

import type { SignupTags } from "./email-list.ts";

// The list's two counts, neither with the address: "signup" when someone asks to join, by the
// plug-in page and link source the form sent, and "subscribed" when a Confirm puts them on the list.
export const countSignup = async (
  name: "signup" | "subscribed",
  tags: SignupTags = {}
): Promise<void> => {
  // Counting must never fail a signup.
  try {
    await track(name, { ...tags });
  } catch (error) {
    console.error(error);
  }
};
