import jdk.internal.org.objectweb.asm.ClassReader;
import jdk.internal.org.objectweb.asm.ClassWriter;
import jdk.internal.org.objectweb.asm.Opcodes;
import jdk.internal.org.objectweb.asm.tree.AbstractInsnNode;
import jdk.internal.org.objectweb.asm.tree.ClassNode;
import jdk.internal.org.objectweb.asm.tree.FieldInsnNode;
import jdk.internal.org.objectweb.asm.tree.InsnList;
import jdk.internal.org.objectweb.asm.tree.MethodInsnNode;
import jdk.internal.org.objectweb.asm.tree.MethodNode;
import jdk.internal.org.objectweb.asm.tree.VarInsnNode;

import java.nio.file.Files;
import java.nio.file.Paths;

/**
 * Adds one call to the HMI+ tile-runtime DrivingProfileBackend(DSIProxy) constructor:
 *
 *   this(proxy.getService(...), ...);                                   // stock
 *   DrivingProfileHook.attach(proxy, this.drivingListener);             // inserted
 *   return;
 *
 * With a third/fourth argument it also patches the clamp listener
 * DrivingProfileBackend$2.updateClampSignal: DrivingProfileHook.clamp(this$0)
 * before its return.
 *
 * Usage: PatchBackend IN.class OUT.class [CLAMP_IN.class CLAMP_OUT.class]
 */
public final class PatchBackend {
    private static final String OWNER = "moi3/performance/DrivingProfileBackend";
    private static final String PROXY = "de/vw/mib/asl/framework/api/dsiproxy/DSIProxy";
    private static final String LISTENER = "org/dsi/ifc/cardrivingcharacteristics/DSICarDrivingCharacteristicsListener";

    public static void main(String[] args) throws Exception {
        ClassNode node = new ClassNode();
        new ClassReader(Files.readAllBytes(Paths.get(args[0]))).accept(node, 0);
        if (!OWNER.equals(node.name)) {
            throw new IllegalStateException("Unexpected class " + node.name);
        }
        boolean hasField = false;
        for (jdk.internal.org.objectweb.asm.tree.FieldNode field : node.fields) {
            hasField |= "drivingListener".equals(field.name) && ("L" + LISTENER + ";").equals(field.desc);
        }
        if (!hasField) {
            throw new IllegalStateException("drivingListener field not found");
        }
        int patched = 0;
        for (MethodNode method : node.methods) {
            if (!"<init>".equals(method.name) || !("(L" + PROXY + ";)V").equals(method.desc)) {
                continue;
            }
            AbstractInsnNode delegate = null;
            for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
                if (insn instanceof MethodInsnNode && "moi3/performance/DrivingProfileHook".equals(((MethodInsnNode) insn).owner)) {
                    throw new IllegalStateException("Already patched");
                }
                if (insn.getOpcode() == Opcodes.INVOKESPECIAL && OWNER.equals(((MethodInsnNode) insn).owner)
                        && "<init>".equals(((MethodInsnNode) insn).name)) {
                    delegate = insn;
                }
            }
            if (delegate == null) {
                throw new IllegalStateException("this(...) call not found");
            }
            InsnList hook = new InsnList();
            hook.add(new VarInsnNode(Opcodes.ALOAD, 1));
            hook.add(new VarInsnNode(Opcodes.ALOAD, 0));
            hook.add(new FieldInsnNode(Opcodes.GETFIELD, OWNER, "drivingListener", "L" + LISTENER + ";"));
            hook.add(new MethodInsnNode(Opcodes.INVOKESTATIC, "moi3/performance/DrivingProfileHook", "attach",
                    "(L" + PROXY + ";L" + LISTENER + ";)V", false));
            method.instructions.insert(delegate, hook);
            patched++;
        }
        if (patched != 1) {
            throw new IllegalStateException("DrivingProfileBackend(DSIProxy) found " + patched + " times");
        }
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        node.accept(writer);
        Files.write(Paths.get(args[1]), writer.toByteArray());
        System.out.println("Patched " + OWNER + ".<init>(DSIProxy)");
        if (args.length == 4) {
            patchClamp(args[2], args[3]);
        }
    }

    private static void patchClamp(String in, String out) throws Exception {
        String owner = OWNER + "$2";
        ClassNode node = new ClassNode();
        new ClassReader(Files.readAllBytes(Paths.get(in))).accept(node, 0);
        if (!owner.equals(node.name)) {
            throw new IllegalStateException("Unexpected class " + node.name);
        }
        int patched = 0;
        for (MethodNode method : node.methods) {
            if (!"updateClampSignal".equals(method.name)
                    || !"(Lorg/dsi/ifc/powermanagement/ClampSignal;I)V".equals(method.desc)) {
                continue;
            }
            for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
                if (insn instanceof MethodInsnNode && "moi3/performance/DrivingProfileHook".equals(((MethodInsnNode) insn).owner)) {
                    throw new IllegalStateException("Clamp listener already patched");
                }
            }
            for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
                if (insn.getOpcode() == Opcodes.RETURN) {
                    InsnList hook = new InsnList();
                    hook.add(new VarInsnNode(Opcodes.ALOAD, 0));
                    hook.add(new FieldInsnNode(Opcodes.GETFIELD, owner, "this$0", "L" + OWNER + ";"));
                    hook.add(new MethodInsnNode(Opcodes.INVOKESTATIC, "moi3/performance/DrivingProfileHook", "clamp",
                            "(Ljava/lang/Object;)V", false));
                    method.instructions.insertBefore(insn, hook);
                    patched++;
                }
            }
        }
        if (patched != 1) {
            throw new IllegalStateException("updateClampSignal return found " + patched + " times");
        }
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        node.accept(writer);
        Files.write(Paths.get(out), writer.toByteArray());
        System.out.println("Patched " + owner + ".updateClampSignal");
    }
}
