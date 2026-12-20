# Thư viện bên thứ ba (lưu cục bộ, không tải từ CDN)

Các file dưới đây được sao chép nguyên vẹn (byte-identical) từ gói npm chính thức. Trang `index.html` chỉ nạp
chúng từ thư mục này, nên dashboard chạy được khi không có Internet và không phụ thuộc CDN.

| File | Gói / phiên bản | Nguồn (tarball npm) | SHA-256 của file | Giấy phép |
|---|---|---|---|---|
| `chart-4.6.2.umd.min.js` | chart.js 4.6.2 (`dist/chart.umd.min.js`) | https://registry.npmjs.org/chart.js/-/chart.js-4.6.2.tgz | `3f288f4f26882c26b58931fb586a9b4f30370b5de38d69dc005b0bd05b08e113` | MIT (`chart.js.LICENSE.md`) |
| `esptool-js-0.4.3.bundle.js` | esptool-js 0.4.3 (`bundle.js`) | https://registry.npmjs.org/esptool-js/-/esptool-js-0.4.3.tgz | `9a7ba7bcf4fadcd2a55c090f0b8f695b3ec419c1ac3daf18eace6ca86ca8ea9a` | Apache-2.0 (`esptool-js.LICENSE`); bên trong có pako 2.1.0 (MIT AND Zlib, ghi chú giấy phép giữ nguyên trong file), tslib (0BSD) và atob-lite (MIT) — các phụ thuộc trong `package.json` của gói |

SHA-256 của tarball: chart.js-4.6.2.tgz `24bdaa65a5f90246ef451c0b47b29463fcfa4ff445d2cfcf684ff8f1a1e949c3`,
esptool-js-0.4.3.tgz `0875fc57659a07e54863deacd4ea05e58d78362ad7b4c240e7bb80b420602131`
(sha1 trùng `npm view <gói>@<phiên bản> dist.shasum`).

Ghi chú:
- `esptool-js-0.4.3.bundle.js` là **ES module** (kết thúc bằng `export {...}`), không tạo biến toàn cục. Trang nạp
  nó bằng `import()` khi bắt đầu nạp/xóa flash. Trình duyệt không cho nạp module từ `file://`, nên trình nạp firmware
  chỉ hoạt động khi mở trang qua máy chủ (http/https); phần còn lại của dashboard vẫn chạy từ `file://`.
- Lỗi đóng gói của chính bản npm 0.4.3: `bundle.js` chứa bản Node của `atob-lite`
  (`Buffer.from(s, "base64").toString("binary")`, dùng khi tải stub lên ESP32). Trình duyệt không có `Buffer` nên
  nếu dùng nguyên trạng sẽ báo "Buffer is not defined" và không nạp được gì. File ở đây KHÔNG bị sửa (SHA-256 như
  bảng trên); `index.html` (hàm `loadEsptool()`) cung cấp đúng phép `Buffer.from(<base64>, "base64").toString()`
  bằng `atob()` trước khi `import()`.
- Khi nâng cấp: thay file, cập nhật tên file trong `index.html`, bảng trên và kiểm tra lại API của esptool-js
  (`ESPLoader`, `Transport`, tuỳ chọn của `writeFlash`) và xem bản mới còn cần phép `Buffer` ở trên không.
