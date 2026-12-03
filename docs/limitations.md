# Known Limitations & Workarounds

## Limitation 1: ESP32 cannot reach a local server on Wokwi's free tier

**What I wanted:** The ESP32 (running in Wokwi) sends sensor data to a dashboard running on my local computer. The dashboard updates in real time.

**What happens:** The ESP32 can send data *out* to the public internet (Day 17's HTTP POST to httpbin.org worked). But it cannot reach a server running on `localhost` or my LAN, because Wokwi's free public gateway does not bridge the simulated ESP32's network to my local machine's network.

**Why:** Wokwi's free tier uses a shared public gateway. Private networking (ESP32 ↔ local server) requires Wokwi's **Private Gateway**, which is a paid feature.

**What I tried:**
- HTTP POST to `http://localhost:3000` from the ESP32 → connection refused (expected—the ESP32's "localhost" is the simulator, not my machine)
- HTTP POST to my machine's LAN IP (e.g., `http://192.168.1.x:3000`) → timeout (the gateway doesn't route inbound to my LAN)
- HTTP POST to httpbin.org → **works** (public internet is reachable)

**Current status:** Dashboard UI is built (Day 18, `dashboard/index.html`) with mock data. The ESP32→dashboard pipeline is blocked by the free-tier limitation, not by code.

**Options to connect end-to-end:**
1. **Wokwi Private Gateway (paid):** The official solution. Bridges the simulated ESP32 to a local network. Cost: Wokwi's paid plan.
2. **Deploy the dashboard to a public URL:** Host `dashboard/index.html` on GitHub Pages, Netlify, or Vercel. Change the ESP32 to POST to that public URL, and the dashboard fetches from the same endpoint. This works within the free tier because both sides talk to the public internet, not to each other's localhost.
3. **Wait for real hardware:** When I have a physical ESP32, it can POST to any server on my LAN. The code is already written—only the URL changes.

**Decision for this challenge:** Option 2 is the most practical within the 30-day window. It keeps everything free and produces a genuinely working end-to-end demo. I'll attempt it in Week 4 if time allows. If not, the dashboard + HTTP POST remain as separate, documented components.
