package bea.jolt;

import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.cert.CertificateException;
import java.util.Arrays;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.TrustManager;

final class WslTransport implements Transport {
    private static final int FRAME_MAGIC = 0x46555831;
    private static final int REQUEST = 3;
    private static final int REPLY = 4;
    private static final int LOGIN = 7;
    private static final int TXCTL = 9;
    private static final int TPNOTRAN = 0x08;
    private static final int TPTRAN = 0x10;
    private static final int MAX_FRAME = 256 * 1024 * 1024;

    private static final class Frame {
        final int type;
        final byte[] payload;

        Frame(int type, byte[] payload) {
            this.type = type;
            this.payload = payload;
        }
    }

    private static final class CallReply {
        final int error;
        final int applicationCode;
        final int errorDetail;
        final byte[] payload;

        CallReply(int error, int applicationCode, int errorDetail, byte[] payload) {
            this.error = error;
            this.applicationCode = applicationCode;
            this.errorDetail = errorDetail;
            this.payload = payload;
        }
    }

    private SSLSocket socket;
    private DataInputStream in;
    private DataOutputStream out;
    private boolean alive;
    private Charset charset = Charset.forName("UTF-8");
    private int receiveTimeout;
    private int nextDescriptor = 1;
    private String transactionId = "";

    private static void string(DataOutputStream out, String value) throws IOException {
        byte[] bytes = value.getBytes(StandardCharsets.UTF_8);
        if (bytes.length > 65535) {
            throw new IOException("Protocol string is too long");
        }
        out.writeShort(bytes.length);
        out.write(bytes);
    }

    private static String string(DataInputStream in) throws IOException {
        int length = in.readUnsignedShort();
        byte[] bytes = new byte[length];
        in.readFully(bytes);
        return new String(bytes, StandardCharsets.UTF_8);
    }

    private static void configureSocket(SSLSocket socket) throws IOException {
        try {
            socket.setTcpNoDelay(true);
            socket.setKeepAlive(true);
            Class<?> socketOption = Class.forName("java.net.SocketOption");
            Class<?> extended = Class.forName("jdk.net.ExtendedSocketOptions");
            java.lang.reflect.Method setter = Socket.class.getMethod("setOption", socketOption, Object.class);
            java.lang.reflect.Method getter = Socket.class.getMethod("getOption", socketOption);
            for (String name : new String[] {"TCP_KEEPIDLE", "TCP_KEEPINTERVAL"}) {
                Object option = extended.getField(name).get(null);
                setter.invoke(socket, option, Integer.valueOf(60));
                Object actual = getter.invoke(socket, option);
                if (!Integer.valueOf(60).equals(actual)) {
                    throw new IOException("Cannot verify " + name);
                }
            }
            if (!socket.getTcpNoDelay() || !socket.getKeepAlive()) {
                throw new IOException("Cannot verify TCP socket settings");
            }
        } catch (ReflectiveOperationException | RuntimeException error) {
            throw new IOException("This Java runtime cannot set TCP keepalive idle/interval", error);
        }
    }

    private static String[] address(String value) throws SessionException {
        if (value == null) {
            throw new SessionException(JoltException.TPEINVAL, null, "APPADDRESS is required");
        }
        String address = value.split(",", 2)[0];
        if (address.startsWith("//")) {
            address = address.substring(2);
        }
        int colon = address.lastIndexOf(':');
        if (colon <= 0 || colon == address.length() - 1) {
            throw new SessionException(JoltException.TPEINVAL, null, "Invalid APPADDRESS: " + value);
        }
        try {
            int port = Integer.parseInt(address.substring(colon + 1));
            if (port < 1 || port > 65535) {
                throw new NumberFormatException();
            }
            return new String[] {address.substring(0, colon), Integer.toString(port)};
        } catch (NumberFormatException error) {
            throw new SessionException(JoltException.TPEINVAL, null, "Invalid APPADDRESS: " + value);
        }
    }

    public void logon(JoltSessionAttributes attributes, String userName, String userRole,
                      String userPassword, String appPassword) throws SessionException {
        String[] address = address(attributes.getStringDef(JoltSessionAttributes.APPADDRESS, null));
        String host = address[0];
        int port = Integer.parseInt(address[1]);
        charset = Charset.forName(System.getProperty("bea.jolt.encoding", "UTF-8"));
        receiveTimeout = attributes.getIntDef(JoltSessionAttributes.RECVTIMEOUT, 60) * 1000;
        int sendTimeout = attributes.getIntDef(JoltSessionAttributes.SENDTIMEOUT, 10) * 1000;
        try {
            SSLContext context = SSLContext.getInstance("TLS");
            context.init(null, new TrustManager[] {new TofuTrustManager(host, port)}, null);
            socket = (SSLSocket) context.getSocketFactory().createSocket();
            socket.setTcpNoDelay(true);
            socket.setKeepAlive(true);
            socket.connect(new InetSocketAddress(host, port), sendTimeout);
            configureSocket(socket);
            socket.setSoTimeout(receiveTimeout);
            socket.startHandshake();
            in = new DataInputStream(socket.getInputStream());
            out = new DataOutputStream(socket.getOutputStream());

            ByteArrayOutputStream payload = new ByteArrayOutputStream();
            DataOutputStream login = new DataOutputStream(payload);
            string(login, "");
            string(login, userName == null ? "" : userName);
            string(login, userRole == null ? "" : userRole);
            String password = appPassword != null ? appPassword : userPassword;
            string(login, password == null ? "" : password);
            login.flush();
            frame(LOGIN, payload.toByteArray());
            Frame reply = frame();
            if (reply.type != LOGIN) {
                throw new IOException("Unexpected login response");
            }
            DataInputStream response = new DataInputStream(new java.io.ByteArrayInputStream(reply.payload));
            int result = response.readInt();
            if (result != 0) {
                throw new SessionException(result, null, "WSL refused the login");
            }
            alive = true;
        } catch (SessionException error) {
            close();
            throw error;
        } catch (GeneralSecurityException error) {
            close();
            throw new SessionException(JoltException.TPESYSTEM, null,
                                       "Cannot initialize TLS: " + error.getMessage());
        } catch (IOException error) {
            close();
            int errno = hasCertificateFailure(error) ? JoltException.TPESYSTEM : JoltException.TPEIO;
            throw new SessionException(errno, null, "WSL connection failed: " + error.getMessage(),
                                       error instanceof Exception ? (Exception) error : null);
        }
    }

    private static boolean hasCertificateFailure(Throwable error) {
        while (error != null) {
            if (error instanceof CertificateException) {
                return true;
            }
            error = error.getCause();
        }
        return false;
    }

    private void close() {
        alive = false;
        if (socket != null) {
            try {
                socket.close();
            } catch (IOException ignored) {
            }
        }
        socket = null;
    }

    public synchronized void endSession() {
        close();
    }

    public synchronized boolean isAlive() {
        return alive && socket != null && socket.isConnected() && !socket.isClosed();
    }

    private void frame(int type, byte[] payload) throws IOException {
        out.writeInt(FRAME_MAGIC);
        out.writeByte(type);
        out.writeInt(payload.length);
        out.write(payload);
        out.flush();
    }

    private Frame frame() throws IOException {
        int magic = in.readInt();
        if (magic != FRAME_MAGIC) {
            throw new IOException("Bad WSL frame magic");
        }
        int type = in.readUnsignedByte();
        int length = in.readInt();
        if (length < 0 || length > MAX_FRAME) {
            throw new IOException("Invalid WSL frame length " + length);
        }
        byte[] payload = new byte[length];
        in.readFully(payload);
        return new Frame(type, payload);
    }

    private static byte[] export(byte[] data) {
        byte[] result = new byte[32 + data.length];
        byte[] type = "CARRAY".getBytes(StandardCharsets.US_ASCII);
        System.arraycopy(type, 0, result, 0, type.length);
        System.arraycopy(data, 0, result, 32, data.length);
        return result;
    }

    private static byte[] unexport(byte[] data) throws IOException {
        if (data.length < 32) {
            throw new IOException("Short typed-buffer response");
        }
        String type = new String(data, 0, 16, StandardCharsets.US_ASCII);
        if (!type.startsWith("CARRAY")) {
            throw new IOException("Unexpected response buffer type " + type.trim());
        }
        return Arrays.copyOfRange(data, 32, data.length);
    }

    private CallReply exchange(int operation, String serviceName, JoltMessage fields,
                               Transaction transaction) throws IOException {
        byte[] document = JoltCodec.request(operation, serviceName, charset, fields);
        int descriptor = nextDescriptor++;
        if (nextDescriptor == 0) {
            nextDescriptor = 1;
        }
        ByteArrayOutputStream payload = new ByteArrayOutputStream();
        DataOutputStream request = new DataOutputStream(payload);
        string(request, ".FUXJOLT");
        request.writeInt(descriptor);
        request.writeInt(transaction == null ? TPNOTRAN : TPTRAN);
        byte[] wrapped = export(document);
        request.writeInt(wrapped.length);
        request.write(wrapped);
        string(request, transaction == null ? "" : transactionId);
        request.flush();
        frame(REQUEST, payload.toByteArray());

        Frame reply = frame();
        if (reply.type != REPLY) {
            throw new IOException("Unexpected WSL response type " + reply.type);
        }
        DataInputStream response = new DataInputStream(new java.io.ByteArrayInputStream(reply.payload));
        int received = response.readInt();
        if (received != descriptor) {
            throw new IOException("Mismatched WSL reply descriptor");
        }
        int error = response.readInt();
        int applicationCode = (int) response.readLong();
        int bytesLength = response.readInt();
        if (bytesLength < 0 || bytesLength > MAX_FRAME) {
            throw new IOException("Invalid reply payload length");
        }
        byte[] bytes = new byte[bytesLength];
        response.readFully(bytes);
        int detail = 0;
        if (response.available() >= 4) {
            detail = response.readInt();
        }
        return new CallReply(error, applicationCode, detail, unexport(bytes));
    }

    private ServiceException serviceError(int error, Object object, String message, int detail) {
        return new ServiceException(error, object, message, detail);
    }

    public JoltDefinition lookup(String type, String name) throws DefinitionException, ServiceException {
        if (!JoltDefAttrs.SERVICE.equals(type)) {
            return null;
        }
        synchronized (this) {
            try {
                CallReply call = exchange(JoltCodec.LOOKUP, name, new JoltMessage(), null);
                if (call.payload.length == 0) {
                    if (call.error == JoltException.TPENOENT) return null;
                    throw serviceError(call.error, null, "Cannot resolve service " + name,
                                       call.errorDetail);
                }
                JoltCodec.Reply reply = JoltCodec.reply(call.payload, charset);
                int error = reply.error != 0 ? reply.error : call.error;
                if (error == JoltException.TPENOENT) {
                    return null;
                }
                if (error != 0) {
                    throw serviceError(error, null, "Cannot resolve service " + name, reply.errorDetail);
                }
                return new JoltDefinition(name, type);
            } catch (IOException error) {
                close();
                throw serviceError(JoltException.TPEIO, null,
                                   "WSL lookup failed: " + error.getMessage(), 0);
            }
        }
    }

    public void call(JoltRemoteService service, Transaction transaction)
        throws ServiceException, TransactionException, ApplicationException {
        synchronized (this) {
            int previousTimeout = receiveTimeout;
            try {
                if (service.isNoTimeout()) {
                    socket.setSoTimeout(0);
                }
                CallReply call = exchange(JoltCodec.CALL, service.getName(), service.getInputs(),
                                          transaction);
                if (call.payload.length == 0) {
                    service.setApplicationCode(call.applicationCode);
                    if (call.error == JoltException.TPESVCFAIL) {
                        throw new ApplicationException(service, call.applicationCode);
                    }
                    throw serviceError(call.error, service,
                                       "Service call failed: " + service.getName(),
                                       call.errorDetail);
                }
                JoltCodec.Reply reply = JoltCodec.reply(call.payload, charset);
                service.replaceOutputs(reply.fields);
                service.setApplicationCode(reply.applicationCode);
                int error = reply.error != 0 ? reply.error : call.error;
                if (error == JoltException.TPESVCFAIL) {
                    throw new ApplicationException(service, reply.applicationCode);
                }
                if (error != 0) {
                    throw serviceError(error, service, "Service call failed: " + service.getName(),
                                       reply.errorDetail != 0 ? reply.errorDetail : call.errorDetail);
                }
            } catch (IOException error) {
                close();
                throw serviceError(JoltException.TPEIO, service,
                                   "WSL call failed: " + error.getMessage(), 0);
            } finally {
                if (socket != null) {
                    try {
                        socket.setSoTimeout(previousTimeout);
                    } catch (IOException ignored) {
                    }
                }
            }
        }
    }

    private int transactionControl(int operation, int timeout, String id, String[] replyId)
        throws IOException {
        ByteArrayOutputStream payload = new ByteArrayOutputStream();
        DataOutputStream request = new DataOutputStream(payload);
        request.writeShort(operation);
        request.writeInt(timeout);
        string(request, id);
        request.flush();
        frame(TXCTL, payload.toByteArray());
        Frame reply = frame();
        if (reply.type != TXCTL) {
            throw new IOException("Unexpected transaction response");
        }
        DataInputStream response = new DataInputStream(new java.io.ByteArrayInputStream(reply.payload));
        int result = response.readInt();
        replyId[0] = string(response);
        return result;
    }

    public synchronized void begin(JoltTransaction transaction, int timeout) throws TransactionException {
        try {
            String[] id = new String[1];
            int result = transactionControl(0, timeout, "", id);
            if (result != 0) {
                throw new TransactionException(result, transaction, "Cannot begin transaction");
            }
            transactionId = id[0];
        } catch (IOException error) {
            close();
            throw new TransactionException(JoltException.TPEIO, transaction,
                                           "Transaction begin failed: " + error.getMessage());
        }
    }

    private void finish(JoltTransaction transaction, int operation) throws TransactionException {
        try {
            int result = transactionControl(operation, 0, transactionId, new String[1]);
            if (result != 0) {
                throw new TransactionException(result, transaction, "Transaction completion failed");
            }
        } catch (IOException error) {
            close();
            throw new TransactionException(JoltException.TPEIO, transaction,
                                           "Transaction completion failed: " + error.getMessage());
        } finally {
            transactionId = "";
        }
    }

    public synchronized void commit(JoltTransaction transaction) throws TransactionException {
        finish(transaction, 1);
    }

    public synchronized void rollback(JoltTransaction transaction) throws TransactionException {
        finish(transaction, 2);
    }
}
