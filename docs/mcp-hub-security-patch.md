# MCP Hub (`https://mcp.chotdiy.store`) Security Patch

## Why This Patch Is Required
During the Phase 0 audit of `cloud/mcp_hub/main.py`, all `/api/*` endpoints (`/api/devices`, `/api/tools`, `/api/logs`) were found to be publicly accessible without authentication. Before `deskbot-api.chotdiy.store` syncs personal user memories into `mcp.chotdiy.store`, `/api/*` MUST require a shared `X-API-Key` secret (`MCP_HUB_API_KEY`).

---

## 1. Patch for `cloud/mcp_hub/main.py`

Add `import secrets` at the top of `cloud/mcp_hub/main.py`, and add the following FastAPI HTTP middleware right after `app = FastAPI(...)`:

```python
import os
import secrets
from fastapi import Request
from fastapi.responses import JSONResponse

MCP_HUB_API_KEY = os.getenv("MCP_HUB_API_KEY", "").strip()

@app.middleware("http")
async def require_api_key_for_api_routes(request: Request, call_next):
    if request.url.path.startswith("/api/"):
        if not MCP_HUB_API_KEY:
            return JSONResponse(
                status_code=503,
                content={"detail": "MCP_HUB_API_KEY is not configured on server"},
            )
        provided = request.headers.get("X-API-Key", "").strip()
        if not provided or not secrets.compare_digest(provided, MCP_HUB_API_KEY):
            return JSONResponse(
                status_code=401,
                content={"detail": "Invalid or missing X-API-Key"},
            )
    return await call_next(request)
```

> **Note on Web UI (`GET /`):** If you also want to protect the web dashboard UI on `https://mcp.chotdiy.store/`, put `mcp.chotdiy.store/` behind Cloudflare Access or add HTTP Basic Auth on `/` while allowing Cloudflare Worker service calls with `X-API-Key` to `/api/*`.

---

## 2. Deployment & Secret Setup

1. Generate a strong random API key (32 bytes hex):
   ```sh
   openssl rand -hex 32
   ```
2. Set `MCP_HUB_API_KEY=<generated_key>` in the `cloud/mcp_hub` `.env` or Docker Compose environment and restart `mcp_hub`.
3. Store the exact same secret in Cloudflare Worker (`cloud/deskbot-cloud`):
   ```sh
   npx wrangler secret put MCP_HUB_API_KEY
   ```

---

## 3. Verification Commands

```sh
# 1. Must reject unauthenticated calls (HTTP 401)
curl -i https://mcp.chotdiy.store/api/tools

# 2. Must succeed with valid X-API-Key (HTTP 200)
curl -i -H "X-API-Key: <generated_key>" https://mcp.chotdiy.store/api/tools
```
