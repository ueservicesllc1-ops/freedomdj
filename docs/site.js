(() => {
  // Lightbox for Gallery screenshots
  const lb = document.getElementById("lightbox");
  const lbImg = document.getElementById("lightboxImg");
  document.querySelectorAll(".gallery-item").forEach((item) => {
    item.addEventListener("click", () => {
      const img = item.querySelector("img");
      if (!img) return;
      lbImg.src = img.src;
      lbImg.alt = img.alt;
      lb.classList.add("open");
    });
  });
  const closeLb = () => lb.classList.remove("open");
  lb.addEventListener("click", closeLb);
  window.addEventListener("keydown", (e) => { if (e.key === "Escape") closeLb(); });

  // Active chapter highlighting in Manual TOC
  const tocLinks = Array.from(document.querySelectorAll(".manual-toc a"));
  const chapters = tocLinks.map((a) => document.querySelector(a.getAttribute("href"))).filter(Boolean);
  if ("IntersectionObserver" in window && chapters.length) {
    const obs = new IntersectionObserver((entries) => {
      entries.forEach((entry) => {
        if (entry.isIntersecting) {
          tocLinks.forEach((a) => a.classList.toggle("active", a.getAttribute("href") === `#${entry.target.id}`));
        }
      });
    }, { rootMargin: "-20% 0px -65% 0px" });
    chapters.forEach((ch) => obs.observe(ch));
  }

  // Contact form handler
  const form = document.getElementById("contactForm");
  const msg = document.getElementById("formMsg");
  if (form) {
    form.addEventListener("submit", (e) => {
      e.preventDefault();
      const name = document.getElementById("cName").value.trim();
      const org = document.getElementById("cOrg").value.trim();
      const email = document.getElementById("cEmail").value.trim();
      const body = document.getElementById("cBody").value.trim();
      if (!name || !email || !body) {
        msg.textContent = "Completa los campos requeridos antes de enviar.";
        return;
      }
      const subject = encodeURIComponent(`Freedom Studios — Consulta de ${name}${org ? " (" + org + ")" : ""}`);
      const mailBody = encodeURIComponent(`Nombre: ${name}\nIglesia / Organización: ${org || "N/A"}\nCorreo: ${email}\n\n${body}`);
      msg.textContent = "Abriendo cliente de correo con tu mensaje preparado...";
      window.location.href = `mailto:contacto@freedomlabs.org?subject=${subject}&body=${mailBody}`;
    });
  }
})();
