# Maintainer: skid <skid@localhost>
pkgname=msedge+
pkgver=1.0.0
pkgrel=2
pkgdesc="MSEdge+ - native C++17 reconstruction of recovered Microsoft Edge legacy shell subsystems"
arch=('x86_64')
license=('MIT')
depends=('glibc' 'gcc-libs')
makedepends=('cmake' 'ninja' 'gcc')
source=()
sha256sums=()

build() {
  cmake -S "$startdir" -B "$startdir/build-pkg" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr
  cmake --build "$startdir/build-pkg"
}

check() {
  ctest --test-dir "$startdir/build-pkg" --output-on-failure
}

package() {
  install -Dm755 "$startdir/build-pkg/edgehtml-recon" "$pkgdir/usr/bin/msedge+"
  install -Dm644 "$startdir/data/msedge+.desktop" "$pkgdir/usr/share/applications/msedge+.desktop"
  install -Dm644 "$startdir/data/msedge+.svg" "$pkgdir/usr/share/icons/hicolor/scalable/apps/msedge+.svg"
  install -Dm644 "$startdir/LICENSE" "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
  install -Dm644 "$startdir/README.md" "$pkgdir/usr/share/doc/$pkgname/README.md"
  install -Dm644 "$startdir/docs/EVIDENCE.md" "$pkgdir/usr/share/doc/$pkgname/EVIDENCE.md"
}
