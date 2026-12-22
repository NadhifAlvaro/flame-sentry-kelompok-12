
/* =========================================
   1. IMPORT FIREBASE
========================================= */

import { initializeApp } from
    "https://www.gstatic.com/firebasejs/13.4.0/firebase-app.js";

import {
    getAuth,
    signInWithEmailAndPassword,
    onAuthStateChanged,
    signOut
} from
    "https://www.gstatic.com/firebasejs/13.4.0/firebase-auth.js";

import {
    getDatabase,
    ref,
    onValue,
    query,
    orderByKey,
    limitToLast
} from
    "https://www.gstatic.com/firebasejs/13.4.0/firebase-database.js";


/* =========================================
   2. KONFIGURASI FIREBASE
========================================= */

// Ambil konfigurasi dari Firebase Console:
// Project settings > General > Your apps > SDK setup

const firebaseConfig = {
  apiKey: "AIzaSyA7bF4o8b-8Un5BKfQ21FeuGMUPhssECQE",
  authDomain: "monitoring-kebakaran-klmpk-11.firebaseapp.com",
  databaseURL: "https://monitoring-kebakaran-klmpk-11-default-rtdb.asia-southeast1.firebasedatabase.app",
  projectId: "monitoring-kebakaran-klmpk-11",
  storageBucket: "monitoring-kebakaran-klmpk-11.firebasestorage.app",
  messagingSenderId: "902614275899",
  appId: "1:902614275899:web:d1d79944e8489f7c55891e"
};

// UID akun Dashboard
const DASHBOARD_UID = "Ym8Wc2Y7LATDGaNj8m4MBNCbRyw2";


/* =========================================
   3. INISIALISASI FIREBASE
========================================= */

const app = initializeApp(firebaseConfig);
const auth = getAuth(app);
const db = getDatabase(app);


/* =========================================
   4. MENGAMBIL ELEMEN HTML
========================================= */

const loginPage = document.getElementById("loginPage");
const dashboardPage = document.getElementById("dashboardPage");

const loginForm = document.getElementById("loginForm");
const loginButton = document.getElementById("loginButton");
const logoutButton = document.getElementById("logoutButton");

const loginMessage = document.getElementById("loginMessage");

const connectionStatus = document.getElementById("connectionStatus");
const nodeIdElement = document.getElementById("nodeId");
const lastUpdateElement = document.getElementById("lastUpdate");

const statusCard = document.getElementById("statusCard");
const fireStatusElement = document.getElementById("fireStatus");
const statusDescription = document.getElementById("statusDescription");

const temperatureElement = document.getElementById("temperature");
const humidityElement = document.getElementById("humidity");
const smokeElement = document.getElementById("smoke");
const flameElement = document.getElementById("flame");

const historyTable = document.getElementById("historyTable");
const historyMessage = document.getElementById("historyMessage");


/* =========================================
   5. VARIABEL MONITORING
========================================= */

let stopStatusListener = null;
let stopHistoryListener = null;


/* =========================================
   6. FUNGSI NOTIFIKASI LOGIN
========================================= */

function showLoginMessage(message, type = "info") {
    loginMessage.textContent = message;
    loginMessage.className = "message " + type;
}


/* =========================================
   7. MENGATUR HALAMAN
========================================= */

function showLoginPage() {
    loginPage.hidden = false;
    dashboardPage.hidden = true;
}

function showDashboardPage() {
    loginPage.hidden = true;
    dashboardPage.hidden = false;
}


/* =========================================
   8. MENERJEMAHKAN STATUS KEBAKARAN
========================================= */

function getStatusInfo(value) {
    const status = String(value).toUpperCase();

    if (status === "0" || status === "AMAN") {
        return {
            name: "AMAN",
            description: "Kondisi terpantau aman.",
            className: "status-aman",
            tableClass: "aman"
        };
    }

    if (status === "1" || status === "WASPADA") {
        return {
            name: "WASPADA",
            description: "Terdapat indikasi yang perlu diperhatikan.",
            className: "status-waspada",
            tableClass: "waspada"
        };
    }

    if (status === "2" || status === "BAHAYA") {
        return {
            name: "BAHAYA",
            description: "Sistem mendeteksi kondisi bahaya!",
            className: "status-bahaya",
            tableClass: "bahaya"
        };
    }

    return {
        name: "MENUNGGU DATA",
        description: "Status belum tersedia.",
        className: "status-unknown",
        tableClass: ""
    };
}


/* =========================================
   9. FORMAT TANGGAL DAN WAKTU
========================================= */

function getDateTime(data) {

    // Prioritaskan tanggal dan waktu yang dikirim Gateway
    if (data.tanggal || data.waktu) {
        return {
            tanggal: data.tanggal || "-",
            waktu: data.waktu || "-"
        };
    }

    // Gunakan timestamp jika tersedia
    if (data.timestamp !== undefined && data.timestamp !== null) {
        let timestamp = Number(data.timestamp);

        // Timestamp 10 digit biasanya dalam detik
        if (timestamp < 100000000000) {
            timestamp *= 1000;
        }

        const date = new Date(timestamp);

        if (!isNaN(date.getTime())) {
            return {
                tanggal: date.toLocaleDateString("id-ID", {
                    day: "2-digit",
                    month: "long",
                    year: "numeric",
                    timeZone: "Asia/Jakarta"
                }),

                waktu: date.toLocaleTimeString("id-ID", {
                    hour: "2-digit",
                    minute: "2-digit",
                    second: "2-digit",
                    hour12: false,
                    timeZone: "Asia/Jakarta"
                })
            };
        }
    }

    return {
        tanggal: "-",
        waktu: "-"
    };
}


/* =========================================
   10. MENAMPILKAN STATUS TERBARU
========================================= */

function updateStatus(data) {

    if (!data) return;

    const info = getStatusInfo(data.status);

    statusCard.className = "status-card " + info.className;

    fireStatusElement.textContent = info.name;
    statusDescription.textContent = info.description;

    temperatureElement.textContent =
        data.suhu ?? "-";

    humidityElement.textContent =
        data.lembap ?? "-";

    smokeElement.textContent =
        data.asap ?? "-";

    // Sesuaikan arti nilai api dengan logika firmware Node
    if (data.api === 1 || data.api === "1") {
        flameElement.textContent = "Terdeteksi";
    } else if (data.api === 0 || data.api === "0") {
        flameElement.textContent = "Tidak terdeteksi";
    } else {
        flameElement.textContent = "-";
    }

    nodeIdElement.textContent = data.id ?? "-";

    const dateTime = getDateTime(data);

    lastUpdateElement.textContent =
        dateTime.tanggal + " " + dateTime.waktu;
}


/* =========================================
   11. MEMBACA DATA TERBARU
========================================= */

function listenLatestData() {

    const statusRef = ref(db, "kebakaran/status");

    stopStatusListener = onValue(
        statusRef,

        (snapshot) => {

            if (snapshot.exists()) {
                const data = snapshot.val();

                updateStatus(data);

                connectionStatus.textContent = "Terhubung";
            } else {
                connectionStatus.textContent = "Belum ada data";
            }

        },

        (error) => {
            console.error("Gagal membaca status:", error);

            connectionStatus.textContent = "Gagal membaca data";
        }
    );
}


/* =========================================
   12. MEMBACA 10 RIWAYAT TERAKHIR
========================================= */

function listenHistory() {

    const historyRef = query(
        ref(db, "kebakaran/data"),
        orderByKey(),
        limitToLast(10)
    );

    stopHistoryListener = onValue(
        historyRef,

        (snapshot) => {

            historyTable.replaceChildren();

            if (!snapshot.exists()) {

                historyTable.innerHTML = `
                    <tr>
                        <td colspan="9" class="empty-row">
                            Belum ada riwayat monitoring.
                        </td>
                    </tr>
                `;

                historyMessage.textContent = "";
                return;
            }

            const records = [];

            snapshot.forEach((childSnapshot) => {
                records.push(childSnapshot.val());
            });

            // Data terbaru ditampilkan di baris paling atas
            records.reverse();

            records.forEach((data, index) => {

                const info = getStatusInfo(data.status);
                const dateTime = getDateTime(data);

                const row = document.createElement("tr");

                const values = [
                    index + 1,
                    dateTime.tanggal,
                    dateTime.waktu,
                    data.id ?? "-",
                    info.name,
                    data.suhu ?? "-",
                    data.lembap ?? "-",
                    data.asap ?? "-",
                    data.api === 1 || data.api === "1"
                        ? "Terdeteksi"
                        : data.api === 0 || data.api === "0"
                            ? "Tidak terdeteksi"
                            : "-"
                ];

                values.forEach((value, columnIndex) => {

                    const cell = document.createElement("td");

                    if (columnIndex === 4) {

                        const badge = document.createElement("span");

                        badge.className =
                            "table-status " + info.tableClass;

                        badge.textContent = value;

                        cell.appendChild(badge);

                    } else {

                        cell.textContent = value;

                    }

                    row.appendChild(cell);
                });

                historyTable.appendChild(row);
            });

            historyMessage.textContent =
                "Menampilkan " + records.length +
                " data monitoring terbaru.";

        },

        (error) => {

            console.error("Gagal membaca riwayat:", error);

            historyTable.innerHTML = `
                <tr>
                    <td colspan="9" class="empty-row">
                        Gagal mengambil riwayat dari Firebase.
                    </td>
                </tr>
            `;

            historyMessage.textContent = error.message;
        }
    );
}


/* =========================================
   13. MEMULAI MONITORING
========================================= */

function mulaiMonitoring() {

    // Hindari listener ganda
    hentikanMonitoring();

    connectionStatus.textContent = "Menghubungkan...";

    listenLatestData();
    listenHistory();
}


/* =========================================
   14. MENGHENTIKAN MONITORING
========================================= */

function hentikanMonitoring() {

    if (stopStatusListener) {
        stopStatusListener();
        stopStatusListener = null;
    }

    if (stopHistoryListener) {
        stopHistoryListener();
        stopHistoryListener = null;
    }
}


/* =========================================
   15. PROSES LOGIN
========================================= */

loginForm.addEventListener("submit", async (event) => {

    event.preventDefault();

    const email = document.getElementById("email").value.trim();
    const password = document.getElementById("password").value;

    loginButton.disabled = true;
    loginButton.textContent = "Memproses...";

    showLoginMessage("Sedang memeriksa akun...", "info");

    try {

        const userCredential = await signInWithEmailAndPassword(
            auth,
            email,
            password
        );

        const user = userCredential.user;

        // Validasi UID Dashboard
        if (user.uid !== DASHBOARD_UID) {

            await signOut(auth);

            throw new Error(
                "Akun berhasil login, tetapi tidak memiliki akses Dashboard."
            );
        }

        showLoginMessage("Login berhasil! Membuka dashboard...", "success");

        alert("Login berhasil! Selamat datang di Dashboard Monitoring.");

        showDashboardPage();

        loginForm.reset();

        mulaiMonitoring();

    } catch (error) {

        console.error("Login gagal:", error);

        let message = error.message;

        if (error.code === "auth/invalid-credential") {
            message = "Email atau password salah.";
        } else if (error.code === "auth/invalid-email") {
            message = "Format email tidak valid.";
        } else if (error.code === "auth/user-disabled") {
            message = "Akun ini telah dinonaktifkan.";
        } else if (error.code === "auth/too-many-requests") {
            message = "Terlalu banyak percobaan. Coba lagi nanti.";
        } else if (error.code === "auth/network-request-failed") {
            message = "Koneksi internet bermasalah.";
        }

        showLoginMessage("Login gagal: " + message, "error");

    } finally {

        loginButton.disabled = false;
        loginButton.textContent = "Login";

    }
});


/* =========================================
   16. PROSES LOGOUT
========================================= */

logoutButton.addEventListener("click", async () => {

    const confirmLogout = confirm(
        "Apakah kamu yakin ingin logout?"
    );

    if (!confirmLogout) return;

    try {

        hentikanMonitoring();

        await signOut(auth);

        showLoginPage();

        showLoginMessage("Kamu berhasil logout.", "success");

        connectionStatus.textContent = "Tidak terhubung";

        alert("Logout berhasil.");

    } catch (error) {

        console.error("Logout gagal:", error);

        alert("Logout gagal: " + error.message);

    }
});


/* =========================================
   17. MEMERIKSA SESI LOGIN
========================================= */

onAuthStateChanged(auth, async (user) => {

    if (user) {

        if (user.uid === DASHBOARD_UID) {

            showDashboardPage();
            mulaiMonitoring();

        } else {

            hentikanMonitoring();

            await signOut(auth);

            showLoginPage();

            showLoginMessage(
                "Akun ini tidak memiliki akses Dashboard.",
                "error"
            );

        }

    } else {

        hentikanMonitoring();
        showLoginPage();

    }

});
