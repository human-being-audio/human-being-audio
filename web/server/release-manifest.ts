import { Schema } from "effect";

// One installer as release.json records it.
const RecordedInstaller = Schema.Struct({
  bytes: Schema.Finite.check(Schema.isGreaterThan(0)),
  file: Schema.String,
  sha256: Schema.String.check(Schema.isPattern(/^[a-f0-9]{64}$/u)),
});

// release.json, the attested record a release holds (factory/release/release.py record()): the
// commit it was built from and each platform's installer. Its other fields are not the site's.
export const ReleaseManifest = Schema.Struct({
  downloads: Schema.Struct({
    linux: RecordedInstaller,
    macos: RecordedInstaller,
    windows: RecordedInstaller,
  }),
  product: Schema.String,
  source: Schema.String.check(Schema.isPattern(/^[a-f0-9]{40}$/u)),
  version: Schema.String,
});
export type ReleaseManifest = typeof ReleaseManifest.Type;
