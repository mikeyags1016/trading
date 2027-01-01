const formatter = new Intl.NumberFormat(undefined, {
  style: "currency",
  currency: "USD",
  minimumFractionDigits: 2,
  maximumFractionDigits: 4,
});

const marketsElement = document.querySelector("#markets");
const noticeElement = document.querySelector("#notice");
const tickerFilterElement = document.querySelector("#ticker-filter");
const positionsOnlyElement = document.querySelector("#positions-only");
let latestState = null;
let renderedAt = null;

function amount(value) {
  const parsed = Number(value);
  return Number.isFinite(parsed) ? formatter.format(parsed) : "—";
}

function contracts(value) {
  const parsed = Number(value);
  return Number.isFinite(parsed) ? parsed.toFixed(2) : "—";
}

function pnlClass(value) {
  const parsed = Number(value);
  if (!Number.isFinite(parsed) || parsed === 0) return "";
  return parsed > 0 ? "positive" : "negative";
}

function timeLabel(value) {
  if (!value) return "Not available";
  return new Date(value).toLocaleTimeString();
}

function setConnection(status, label) {
  const element = document.querySelector("#connection");
  element.className = `connection ${status}`;
  element.innerHTML = `<i></i>${label}`;
}

function renderSummary(markets) {
  const openPositions = markets.filter((market) =>
    market.position?.available && Number(market.position.position_fp) !== 0
  );
  const realized = markets.reduce(
    (sum, market) => sum + Number(market.position?.realized_pnl_dollars || 0),
    0
  );
  const exposure = markets.reduce(
    (sum, market) => sum + Number(market.position?.market_exposure_dollars || 0),
    0
  );
  const fees = markets.reduce(
    (sum, market) => sum + Number(market.position?.fees_paid_dollars || 0),
    0
  );

  document.querySelector("#tracked-count").textContent = markets.length;
  document.querySelector("#position-count").textContent = openPositions.length;
  const realizedElement = document.querySelector("#realized-total");
  realizedElement.textContent = amount(realized);
  realizedElement.className = `metric-value ${pnlClass(realized)}`;
  document.querySelector("#exposure-total").textContent = amount(exposure);
  document.querySelector("#fees-total").textContent = amount(fees);
}

function levelList(levels, side) {
  if (!levels?.length) {
    return '<div class="empty-levels">No bids</div>';
  }
  return levels.map((level, index) => `
    <div class="level-row ${index === 0 ? "best" : ""}">
      <span>$${(Number(level.price_cents) / 100).toFixed(2)}</span>
      <span>${contracts(Number(level.quantity_centi) / 100)}</span>
    </div>
  `).join("");
}

function marketCard(market) {
  const position = market.position || {};
  const book = market.book || {};
  const netPosition = Number(position.position_fp || 0);
  const sideLabel = netPosition > 0 ? "YES" : netPosition < 0 ? "NO" : "FLAT";
  const sideClass = netPosition > 0 ? "positive" : netPosition < 0 ? "negative" : "";
  const bookStatus = book.initialized
    ? `SEQ ${book.sequence}`
    : "WAITING FOR SNAPSHOT";

  return `
    <article class="market-card">
      <header class="market-head">
        <div>
          <h3>${market.ticker}</h3>
          <p>${market.event_ticker || "Federal rates decision"}</p>
        </div>
        <span class="book-status">${bookStatus}</span>
      </header>
      <section class="position-grid" aria-label="Position metrics">
        <div class="position-item">
          <span>Position</span>
          <strong class="${sideClass}">${contracts(netPosition)} ${sideLabel}</strong>
        </div>
        <div class="position-item">
          <span>Cost exposure</span>
          <strong>${amount(position.market_exposure_dollars)}</strong>
        </div>
        <div class="position-item">
          <span>Realized P&amp;L</span>
          <strong class="${pnlClass(position.realized_pnl_dollars)}">${amount(position.realized_pnl_dollars)}</strong>
          <small>Before fees</small>
        </div>
        <div class="position-item">
          <span>Fees paid</span>
          <strong>${amount(position.fees_paid_dollars)}</strong>
        </div>
        <div class="position-item">
          <span>Unrealized P&amp;L</span>
          <strong>Not implemented</strong>
          <small>Reserved for your calculation</small>
        </div>
      </section>
      <section class="book-grid" aria-label="Order book">
        <div class="book-side">
          <div class="book-title yes">YES bids <small>${book.yes_bids?.length || 0} levels</small></div>
          <div class="level-header"><span>Price</span><span>Contracts</span></div>
          ${levelList(book.yes_bids, "yes")}
        </div>
        <div class="book-side no-side">
          <div class="book-title no">NO bids <small>${book.no_bids?.length || 0} levels</small></div>
          <div class="level-header"><span>Price</span><span>Contracts</span></div>
          ${levelList(book.no_bids, "no")}
        </div>
      </section>
    </article>
  `;
}

function renderMarkets() {
  if (!latestState) return;
  const filter = tickerFilterElement.value.trim().toUpperCase();
  const positionsOnly = positionsOnlyElement.checked;
  const filtered = (latestState.markets || [])
    .filter((market) => !filter || market.ticker.toUpperCase().includes(filter))
    .filter((market) => !positionsOnly ||
      (market.position?.available && Number(market.position.position_fp) !== 0))
    .sort((left, right) => left.ticker.localeCompare(right.ticker));

  document.querySelector("#visible-count").textContent = filtered.length;
  marketsElement.innerHTML = filtered.map(marketCard).join("");
  if (!filtered.length) {
    marketsElement.innerHTML = '<div class="empty-levels">No markets match this filter.</div>';
  }
}

function render(state) {
  latestState = state;
  const markets = state.markets || [];
  renderSummary(markets);

  const environment = document.querySelector("#environment");
  environment.textContent = state.environment || "UNKNOWN";
  environment.className = `environment ${
    state.environment === "DEMO" ? "demo" : "production"
  }`;

  const marketTime = Number(state.updated_at_ms);
  const positionsTime = Number(state.positions_updated_at_ms);
  document.querySelector("#updated-at").textContent = timeLabel(marketTime);
  const positionsAge = Date.now() - positionsTime;
  document.querySelector("#positions-updated-at").textContent =
    `Positions refreshed ${timeLabel(positionsTime)}${
      positionsAge > 90000 ? " · stale" : ""
    }`;
  renderedAt = marketTime;
  renderMarkets();
}

async function poll() {
  try {
    const response = await fetch("/api/state", { cache: "no-store" });
    const state = await response.json();
    if (!response.ok) {
      noticeElement.textContent = state.error || "Dashboard data unavailable.";
      noticeElement.classList.add("visible");
      setConnection("stale", "Waiting for app");
      return;
    }

    noticeElement.classList.remove("visible");
    if (Number(state.updated_at_ms) !== renderedAt) {
      render(state);
    }
    const age = Date.now() - Number(state.updated_at_ms);
    setConnection(age < 15000 ? "live" : "stale", age < 15000 ? "Live" : "Stale data");
  } catch (error) {
    noticeElement.textContent = `Dashboard server unavailable: ${error.message}`;
    noticeElement.classList.add("visible");
    setConnection("stale", "Disconnected");
  }
}

tickerFilterElement.addEventListener("input", renderMarkets);
positionsOnlyElement.addEventListener("change", renderMarkets);
poll();
window.setInterval(poll, 1000);
