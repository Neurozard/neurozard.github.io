// Startet `vite preview` über die Programmschnittstelle auf einem freien Port.
import { preview } from 'vite';
import { fileURLToPath } from 'node:url';

export async function starteVorschau() {
  const server = await preview({ root: fileURLToPath(new URL('..', import.meta.url)), preview: { port: 4180 } });
  return { url: server.resolvedUrls.local[0], ende: () => server.httpServer.close() };
}
