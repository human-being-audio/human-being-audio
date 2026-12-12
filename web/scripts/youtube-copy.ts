import { mkdirSync } from "node:fs";
import path from "node:path";
import { parseArgs } from "node:util";

import sharp from "sharp";

import { readSessions } from "../lib/youtube-fs.ts";
import { channelCopy, videoCopies, youtubeProblems } from "../lib/youtube.ts";

// node scripts/youtube-copy.ts [--thumbnails <dir>] > youtube-launch-copy.md
// Prints the channel's copy and every demo video's title and description, with the files to
// upload, as Markdown. --thumbnails also writes each video's poster as a 1280×720 JPEG into <dir>:
// YouTube takes JPG, GIF or PNG thumbnails, and the site's posters are WebP.
const { values } = parseArgs({ options: { thumbnails: { type: "string" } } });

const sessions = readSessions();
const channel = channelCopy(sessions);
const videos = videoCopies(sessions);
const problems = youtubeProblems(channel, videos);
if (problems.length > 0) {
  console.error(problems.join("\n"));
  process.exit(1);
}

const fence = (text: string): string => ["```text", text, "```"].join("\n");
const publicPath = (src: string): string => `web/public${src}`;

const lines = [
  `# ${channel.name} on YouTube`,
  "",
  "## Channel",
  "",
  `- **Name:** ${channel.name}`,
  ...channel.links.map(({ title, url }) => `- **Link:** ${title}, ${url}`),
  "- **Description:**",
  "",
  fence(channel.description),
  "",
  "## Playlists",
  "",
  ...channel.playlists.map(
    ({ products, title }) =>
      `- **${title}** (${products.length}): ${products.map(({ name }) => name).join(", ")}`
  ),
  "",
  "## Videos",
  "",
  "Upload each as Unlisted, check it plays and reads right, then publish them in this order: the order their posters number the sessions in.",
  "",
  ...videos.flatMap(
    ({ captions, description, file, poster, product, session, title }) => [
      `### ${session}. ${product.name}`,
      "",
      `- **File:** \`${publicPath(file)}\``,
      `- **Captions:** \`${publicPath(captions)}\` (WebVTT, English)`,
      `- **Thumbnail:** ${values.thumbnails === undefined ? `\`${publicPath(poster)}\`, as a JPEG from --thumbnails` : `\`${product.slug}.jpg\``}`,
      "- **Title:**",
      "",
      fence(title),
      "",
      "- **Description:**",
      "",
      fence(description),
      "",
    ]
  ),
];
console.log(lines.join("\n"));

if (values.thumbnails !== undefined) {
  const out = path.resolve(values.thumbnails);
  mkdirSync(out, { recursive: true });
  await Promise.all(
    videos.map(async ({ poster, product }) => {
      await sharp(path.join(import.meta.dirname, "..", "public", poster))
        .resize(1280, 720, { fit: "cover" })
        .jpeg({ mozjpeg: true, quality: 90 })
        .toFile(path.join(out, `${product.slug}.jpg`));
    })
  );
  console.error(`${videos.length} thumbnails in ${out}`);
}
