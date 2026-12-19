# Maintainer: skid <skid@localhost>
pkgname=msedge+
pkgver=1.0.0
pkgrel=5
pkgdesc="MSEdge+ - experimental native C++17 browser reconstruction with ChakraCore"
arch=('x86_64')
license=('MIT')
depends=('glibc' 'gcc-libs' 'curl' 'libpng' 'libjpeg-turbo' 'libwebp' 'gtk3')
makedepends=('cmake' 'ninja' 'gcc' 'pkgconf')
_chakraver=1.11.24
source=(
  "chakracore-$_chakraver-linux-x64.tar.gz::https://chakra-core.shortdev.de/releases/v${_chakraver}/cc_linux_x64_1_11_24.tar.gz"
)
sha256sums=('939283618139D6C4223842D79C176C3691296BCE5368D54CB9805616A94EB605')

build() {
  rm -rf "$startdir/build-pkg"
  cmake -S "$startdir" -B "$startdir/build-pkg" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DEDGEHTML_CHAKRA_ROOT="$srcdir/ChakraCoreFiles"
  cmake --build "$startdir/build-pkg"
}

check() {
  ctest --test-dir "$startdir/build-pkg" --output-on-failure
}

package() {
  cmake --install "$startdir/build-pkg" --prefix "$pkgdir/usr"
  install -Dm644 "$srcdir/ChakraCoreFiles/lib/libChakraCore.so" "$pkgdir/usr/lib/msedge+/libChakraCore.so"
  install -Dm644 "$srcdir/ChakraCoreFiles/LICENSE" "$pkgdir/usr/share/licenses/$pkgname/ChakraCore-LICENSE"
  install -Dm644 "$startdir/data/msedge+.desktop" "$pkgdir/usr/share/applications/msedge+.desktop"
  install -Dm644 "$startdir/data/msedge+.svg" "$pkgdir/usr/share/icons/hicolor/scalable/apps/msedge+.svg"
  install -Dm644 "$startdir/LICENSE" "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
  install -Dm644 "$startdir/README.md" "$pkgdir/usr/share/doc/$pkgname/README.md"
  install -Dm644 "$startdir/docs/EVIDENCE.md" "$pkgdir/usr/share/doc/$pkgname/EVIDENCE.md"
}
