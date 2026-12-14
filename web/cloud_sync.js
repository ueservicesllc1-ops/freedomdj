// Freedom DJ Pro — Cloud Sync Module (Firebase Firestore + Backblaze B2 ready)
(() => {
  const firebaseConfig = {
    apiKey: "AIzaSyD4perOErlrS4KUZpekpUV05Itf7pB4c3c",
    authDomain: "freedomdj.firebaseapp.com",
    projectId: "freedomdj",
    storageBucket: "freedomdj.firebasestorage.app",
    messagingSenderId: "531669758083",
    appId: "1:531669758083:web:450b9a39ab43bc5c036bb6",
    measurementId: "G-G0ZWRRNN3E"
  };

  const B2_MANIFEST_URL = "https://f005.backblazeb2.com/file/freedomdj/backgrounds_manifest.json";

  const cloud = {
    ready: false,
    db: null,
    status: "Conectando a Firestore + B2...",
    b2BaseUrl: "https://f005.backblazeb2.com/file/freedomdj",
    onStatus: null,
    onCloudSongs: null,
    onCloudAnnouncements: null,
    onCloudBgCollections: null,

    setStatus(msg) {
      this.status = msg;
      if (this.onStatus) this.onStatus(msg, this.ready);
    },

    init() {
      try {
        if (!window.firebase || !window.firebase.firestore) {
          this.setStatus("Modo Offline (sin conexión a Firebase)");
          return;
        }
        if (!window.firebase.apps.length) window.firebase.initializeApp(firebaseConfig);
        this.db = window.firebase.firestore();
        this.ready = true;
        this.setStatus("Firestore conectado (freedomdj)");
        this.pullAll();
      } catch (e) {
        this.ready = false;
        this.setStatus("Firestore offline: " + (e.message || e));
      }
    },

    async pullAll() {
      if (!this.db) return;
      try {
        this.setStatus("Sincronizando con Firestore...");
        const snap = await this.db.collection("songs").limit(500).get();
        const remoteSongs = [];
        snap.forEach((doc) => {
          const d = doc.data();
          if (d && d.title) {
            remoteSongs.push({
              id: doc.id,
              title: String(d.title),
              artist: String(d.artist || "Sin Artista"),
              lang: String(d.lang || "es"),
              raw: String(d.raw || ""),
              updatedAt: d.updatedAt || 0
            });
          }
        });
        if (this.onCloudSongs && remoteSongs.length) this.onCloudSongs(remoteSongs);

        // Also pull shared cloud announcements (Backblaze B2 URLs) if present
        const aSnap = await this.db.collection("announcements").limit(100).get();
        const remoteImgs = [];
        aSnap.forEach((doc) => {
          const d = doc.data();
          if (d && d.url) remoteImgs.push({ id: doc.id, name: d.name || "Anuncio", path: d.url, isCloud: true });
        });
        if (this.onCloudAnnouncements && remoteImgs.length) this.onCloudAnnouncements(remoteImgs);

        // Pull shared Backblaze B2 HD Background Collections manifest (CORS-enabled)
        try {
          const r = await fetch(B2_MANIFEST_URL, { mode: "cors", cache: "no-cache" });
          if (r.ok) {
            const b2Cols = await r.json();
            if (Array.isArray(b2Cols) && b2Cols.length && this.onCloudBgCollections) {
              this.onCloudBgCollections(b2Cols);
            }
          }
        } catch {}

        this.setStatus(`Firestore + B2 conectados (${remoteSongs.length} canciones en nube)`);
      } catch (e) {
        this.setStatus("Firestore listo (verifica reglas de lectura/escritura)");
      }
    },

    async upsertSong(song) {
      if (!this.db || !song || !song.id) return;
      try {
        await this.db.collection("songs").doc(song.id).set({
          title: song.title || "",
          artist: song.artist || "",
          lang: song.lang || "es",
          raw: song.raw || "",
          updatedAt: Date.now()
        }, { merge: true });
      } catch {}
    },

    async deleteSong(id) {
      if (!this.db || !id) return;
      try { await this.db.collection("songs").doc(id).delete(); } catch {}
    },

    setB2BaseUrl(url) {
      this.b2BaseUrl = (url || "").trim().replace(/\/+$/, "");
      localStorage.setItem("fdj_b2_url", this.b2BaseUrl);
    }
  };

  window.FreedomCloud = cloud;
})();
