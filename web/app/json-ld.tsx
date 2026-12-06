import { serializeJsonLd } from "../lib/structured-data.ts";

interface JsonLdProps {
  data: unknown;
}

const JsonLd = ({ data }: JsonLdProps) => (
  <script type="application/ld+json">{serializeJsonLd(data)}</script>
);

export default JsonLd;
