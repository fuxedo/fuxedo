package bea.jolt;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.attribute.PosixFilePermissions;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import javax.net.ssl.X509TrustManager;

final class TofuTrustManager implements X509TrustManager {
    private final Path pin;

    TofuTrustManager(String host, int port) {
        String keys = System.getenv("FUXKEYS");
        if (keys == null || keys.isEmpty()) {
            keys = System.getProperty("user.home", ".") + "/.fuxkeys";
        }
        pin = java.nio.file.Paths.get(keys, "pins", sanitize("wsl-" + host + "-" + port));
    }

    private static String sanitize(String name) {
        StringBuilder result = new StringBuilder(name.length());
        for (int i = 0; i < name.length(); i++) {
            char c = name.charAt(i);
            result.append(Character.isLetterOrDigit(c) ? c : '_');
        }
        return result.toString();
    }

    private static String fingerprint(X509Certificate certificate) throws CertificateException {
        try {
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(certificate.getEncoded());
            StringBuilder result = new StringBuilder(digest.length * 2);
            for (byte value : digest) {
                result.append(String.format("%02x", value & 0xff));
            }
            return result.toString();
        } catch (NoSuchAlgorithmException error) {
            throw new CertificateException("SHA-256 is unavailable", error);
        }
    }

    public void checkClientTrusted(X509Certificate[] chain, String authType) {
    }

    public void checkServerTrusted(X509Certificate[] chain, String authType) throws CertificateException {
        if (chain == null || chain.length == 0) {
            throw new CertificateException("Server sent no certificate");
        }
        String fingerprint = fingerprint(chain[0]);
        try {
            if (Files.exists(pin)) {
                String pinned = new String(Files.readAllBytes(pin), StandardCharsets.UTF_8).trim();
                if (!pinned.equals(fingerprint)) {
                    throw new CertificateException("WSL certificate fingerprint does not match the pin");
                }
                return;
            }
            Files.createDirectories(pin.getParent());
            Path temporary = pin.resolveSibling(pin.getFileName().toString() + ".tmp");
            Files.write(temporary, (fingerprint + "\n").getBytes(StandardCharsets.UTF_8));
            try {
                Files.setPosixFilePermissions(temporary, PosixFilePermissions.fromString("rw-------"));
            } catch (UnsupportedOperationException ignored) {
            }
            try {
                Files.move(temporary, pin, StandardCopyOption.ATOMIC_MOVE,
                           StandardCopyOption.REPLACE_EXISTING);
            } catch (AtomicMoveNotSupportedException error) {
                Files.move(temporary, pin, StandardCopyOption.REPLACE_EXISTING);
            }
        } catch (IOException error) {
            throw new CertificateException("Cannot access the WSL pin store", error);
        }
    }

    public X509Certificate[] getAcceptedIssuers() {
        return new X509Certificate[0];
    }
}
