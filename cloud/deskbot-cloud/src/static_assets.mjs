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

// Serves the Flutter Web user app (PWA) mounted at /app/.
export async function serveNemoWebApp(request, env) {
  const url = new URL(request.url);
  if (url.pathname === "/app") {
    return Response.redirect(`${url.origin}/app/${url.search}`, 302);
  }
  if (!url.pathname.startsWith("/app/")) return null;
  if (!["GET", "HEAD"].includes(request.method)) {
    return new Response("Method not allowed", { status: 405, headers: { Allow: "GET, HEAD" } });
  }
  if (!env.ASSETS) return new Response("Web app unavailable", { status: 404 });

  let resp = await env.ASSETS.fetch(request);
  if (resp.status === 404 && !WEB_APP_ASSET_EXT_RE.test(url.pathname)) {
    const indexReq = new Request(new URL("/app/index.html", url.origin).toString(), {
      method: request.method,
      headers: request.headers,
    });
    resp = await env.ASSETS.fetch(indexReq);
  }

  if (
    resp.ok &&
    (url.pathname === "/app/" ||
      url.pathname === "/app/index.html" ||
      url.pathname === "/app/flutter_bootstrap.js" ||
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
