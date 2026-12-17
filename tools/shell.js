// The Studio's frame, shared by every screen (docs/studio-redesign.md): the section menu on the left and the name at
// the top left. A page loads this right after its <header id="head">, and leaves its first grid column for the menu.
(() => {
  const SECTIONS = [
    ["maps", "/", "Maps", "Build and change maps",
     '<path d="M3 6l6-3 6 3 6-3v15l-6 3-6-3-6 3z"/><path d="M9 3v15M15 6v15"/>'],
    ["vehicles", "/vehicles", "Vehicles", "Change, copy and paint vehicles",
     '<circle cx="6" cy="16" r="3.5"/><circle cx="18" cy="16" r="3.5"/><path d="M6 16l4-6h5l3 6M10 10L8 7H6"/>'],
    ["riders", "/riders", "Riders", "Add riders and give them their own look",
     '<circle cx="12" cy="7" r="3.5"/><path d="M5 21c0-4 3-7 7-7s7 3 7 7"/>'],
    ["music", "/music", "Music", "Your own songs",
     '<path d="M9 18V5l11-2v13"/><circle cx="6" cy="18" r="3"/><circle cx="17" cy="16" r="3"/>'],
    ["sounds", "/sounds", "Sounds", "Your own voices, hits and engine noises",
     '<path d="M4 9h4l5-4v14l-5-4H4z"/><path d="M17 9c1.3 1.6 1.3 4.4 0 6M19.5 6.5c2.8 3 2.8 8 0 11"/>'],
    ["library", "/library", "Library", "Your own models and pictures, to use anywhere",
     '<path d="M4 4h4v16H4zM10 4h4v16h-4zM16 5l4-1 1 15-4 1z"/>'],
  ];
  // Which section this page is, from its address: the vehicle page serves three of them.
  const here = SECTIONS.find(s => s[1] === location.pathname) || SECTIONS[0];
  window.STUDIO_SECTION = here[0];

  const style = document.createElement("style");
  style.textContent = `
    #brand{display:flex;align-items:baseline;gap:8px;min-width:172px;flex:none;white-space:nowrap;font:13px "Segoe UI",system-ui,sans-serif}
    #brand b{font-size:15px}#brand b span{color:#f08020}#brand h1{margin:0;font-size:13px;font-weight:600;color:#9aa3ad}
    #brand i{font:700 10px "Segoe UI",system-ui,sans-serif;letter-spacing:.06em;color:#f08020;border:1px solid #f08020;border-radius:4px;padding:0 4px}
    #unsaved{display:none;flex:none;font:700 13px "Segoe UI",system-ui,sans-serif;color:#fff;background:#d22;border-radius:5px;padding:4px 10px}
    #sections{display:flex;flex-direction:column;gap:6px;padding:8px 6px;background:#15181d;border-right:1px solid #262b32;overflow:auto;
      font:12px "Segoe UI",system-ui,sans-serif}
    #sections a{display:flex;flex-direction:column;align-items:center;gap:3px;padding:9px 0;border-radius:9px;text-decoration:none;color:#9aa3ad}
    #sections a:hover{background:#21262d;color:#e4e8ed}
    #sections a[aria-current]{background:#f08020;color:#14100b;font-weight:600}
    #sections svg{width:22px;height:22px;fill:none;stroke:currentColor;stroke-width:1.7;stroke-linejoin:round}`;
  document.head.append(style);

  const brand = document.createElement("div");
  brand.id = "brand";
  brand.innerHTML = `<b>QPR2 <span>Studio</span></b><h1>${here[2]}</h1><i title="The Studio is still being worked on. Keep a copy of work you care about: Mods tab, Export all.">BETA</i>`;
  const head = document.getElementById("head");
  head.prepend(brand);

  // Bold red while there is work not saved. The page says so through window.studioUnsaved(); it is asked a few
  // times a second because changes are made from many places (dragging, brushes, typing).
  const unsaved = document.createElement("span");
  unsaved.id = "unsaved";
  unsaved.setAttribute("role", "status");
  unsaved.textContent = "UNSAVED CHANGES";
  brand.after(unsaved);
  setInterval(() => { unsaved.style.display = window.studioUnsaved && window.studioUnsaved() ? "inline-block" : "none"; }, 250);

  const menu = document.createElement("nav");
  menu.id = "sections";
  menu.setAttribute("aria-label", "Sections");
  menu.innerHTML = SECTIONS.map(([id, url, name, about, icon]) =>
    `<a href="${url}" title="${about}"${id === here[0] ? ' aria-current="page"' : ""}><svg viewBox="0 0 24 24" aria-hidden="true">${icon}</svg>${name}</a>`).join("");
  head.after(menu);

  document.title = "QPR2 Studio: " + here[2].toLowerCase();
})();
