// Only the explicitly mounted public asset namespace reaches the static binding.
export async function serveStaticAsset(request, env) {
  const url = new URL(request.url);
  if (!url.pathname.startsWith("/assets/")) return null;
  if (!["GET", "HEAD"].includes(request.method)) {
    return new Response("Method not allowed", { status: 405, headers: { Allow: "GET, HEAD" } });
  }
  if (!env.ASSETS) return new Response("Assets unavailable", { status: 404 });
  return env.ASSETS.fetch(request);
}

const WEB_APP_ASSET_EXT_RE = /\.(js|mjs|wasm|json|png|jpg|jpeg|webp|svg|ico|css|ttf|otf|woff2?|map|txt)$/i;

const DB001_BETA_WEB_MOUNT = "/app/db001-beta";

// Serve the stable Flutter PWA and its separately packaged DB-001 beta.
export async function serveNemoWebApp(request, env) {
  const url = new URL(request.url);
  const beta = url.pathname === DB001_BETA_WEB_MOUNT ||
    url.pathname.startsWith(`${DB001_BETA_WEB_MOUNT}/`);
  const mount = beta ? DB001_BETA_WEB_MOUNT : "/app";
  if (beta && env.FLEET_ENV === "staging") return new Response(null, { status: 404 });
  if (url.pathname === mount) {
    return Response.redirect(`${url.origin}${mount}/${url.search}`, 302);
  }
  if (!url.pathname.startsWith("/app/")) return null;
  if (!["GET", "HEAD"].includes(request.method)) {
    return new Response("Method not allowed", { status: 405, headers: { Allow: "GET, HEAD" } });
  }
  if (!env.ASSETS) return new Response("Web app unavailable", { status: 404 });

  let resp = await env.ASSETS.fetch(request);
  if (resp.status === 404 && !WEB_APP_ASSET_EXT_RE.test(url.pathname)) {
    const indexReq = new Request(new URL(`${mount}/index.html`, url.origin).toString(), {
      method: request.method,
      headers: request.headers,
    });
    resp = await env.ASSETS.fetch(indexReq);
  }

  if (
    resp.ok &&
    (url.pathname === `${mount}/` ||
      url.pathname === `${mount}/index.html` ||
      url.pathname === `${mount}/flutter_bootstrap.js` ||
      !WEB_APP_ASSET_EXT_RE.test(url.pathname))
  ) {
    const headers = new Headers(resp.headers);
    headers.set("Cache-Control", "no-cache");
    return new Response(resp.body, {
      status: resp.status,
      statusText: resp.statusText,
      headers,
    });
  }
  return resp;
}
