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
