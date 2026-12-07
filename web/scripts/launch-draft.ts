import { isProductSlug } from "../lib/catalog.ts";
import { readProductChangelog } from "../lib/changelog-fs.ts";
import { composeLaunch } from "../lib/digest.ts";
import { createDraft, emailList } from "../lib/email-list.ts";

// node --env-file=.env.production.local scripts/launch-draft.ts <slug>
// Creates the launch mail for one plug-in as a draft broadcast in Resend, from its newest release
// note, for the owner to read and send in Resend's dashboard. It sends nothing.
const [slug] = process.argv.slice(2);
if (slug === undefined || !isProductSlug(slug)) {
  console.error("Usage: node scripts/launch-draft.ts <product slug>");
  process.exit(2);
}
const config = emailList();
if (config === null) {
  console.error(
    "The email list's variables are not all set: see factory/release/README.md, Email list."
  );
  process.exit(1);
}
const mail = composeLaunch(slug, readProductChangelog, config.postalAddress);
if (mail === null) {
  console.error(`products/${slug}/docs/releases has no release note.`);
  process.exit(1);
}
const id = await createDraft(config, mail);
console.log(
  `Draft "${mail.subject}" (${id}) is in Resend's Broadcasts, unsent.`
);
