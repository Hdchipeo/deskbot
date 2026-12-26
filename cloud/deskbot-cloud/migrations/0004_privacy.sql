CREATE TABLE IF NOT EXISTS privacy_requests (
 id TEXT PRIMARY KEY, email TEXT NOT NULL, message TEXT NOT NULL, created INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS privacy_created ON privacy_requests(created);
