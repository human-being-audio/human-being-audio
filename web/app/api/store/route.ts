import { route } from "../../../server/runtime.ts";
import { storeStatusResponse } from "../../../server/store-status.ts";

// GET /api/store: whether this deployment can sell each item it offers, read fresh from Polar for
// the daily store watch (.github/workflows/store-watch.yml). One Polar read a request: the watch
// asks again when Polar blinks.
export const dynamic = "force-dynamic";

export const GET = route("GET /api/store", () => storeStatusResponse());
