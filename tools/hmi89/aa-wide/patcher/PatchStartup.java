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
 * Patches the factory H42.325.89 StartupHandler.startAndroidAutoService2 so the
 * canvas height requested from the phone goes through the aa-wide module:
 *
 *   ...stock code picks width (local 6) and height (local 5)...
 *   height = AaWide.streamHeight(width, height);              // inserted
 *   width = AaWide.streamWidth(width, height);                // inserted
 *   ...stock code builds ServiceConfiguration(width, height, ...)...
 *
 * The call is inserted right before the first read of the
 * smartphoneintegrationAPI field, where all width/height branches have merged.
 * The stock local-variable layout is checked first.
 *
 * Usage: PatchStartup IN.class OUT.class
 */
public final class PatchStartup {
    private static final String OWNER = "de/vw/mib/asl/internal/androidauto/handler/StartupHandler";
    private static final String CONFIG = "de/vw/mib/configuration/ConfigurationManagerValueSetter";

    public static void main(String[] args) throws Exception {
        ClassNode node = new ClassNode();
        new ClassReader(Files.readAllBytes(Paths.get(args[0]))).accept(node, 0);
        if (!OWNER.equals(node.name)) {
            throw new IllegalStateException("Unexpected class " + node.name);
        }
        MethodNode target = null;
        for (MethodNode method : node.methods) {
            if ("startAndroidAutoService2".equals(method.name) && "()V".equals(method.desc)) {
                target = method;
            }
        }
        if (target == null) {
            throw new IllegalStateException("startAndroidAutoService2 not found");
        }
        // Stock layout: getLayoutAndroidAutoCanvasDimensionHeight -> istore 5, ...Width -> istore 6.
        expectStore(target, "getLayoutAndroidAutoCanvasDimensionHeight", 5);
        expectStore(target, "getLayoutAndroidAutoCanvasDimensionWidth", 6);
        AbstractInsnNode anchor = null;
        for (AbstractInsnNode insn = target.instructions.getFirst(); insn != null; insn = insn.getNext()) {
            if (insn instanceof MethodInsnNode && "moi3/aawide/AaWide".equals(((MethodInsnNode) insn).owner)) {
                throw new IllegalStateException("Already patched");
            }
            if (anchor == null && insn.getOpcode() == Opcodes.GETFIELD
                    && "smartphoneintegrationAPI".equals(((FieldInsnNode) insn).name)) {
                anchor = insn.getPrevious();   // the aload_0 that loads "this" for the field read
            }
        }
        if (anchor == null || anchor.getOpcode() != Opcodes.ALOAD || ((VarInsnNode) anchor).var != 0) {
            throw new IllegalStateException("Insertion point not found");
        }
        InsnList hook = new InsnList();
        hook.add(new VarInsnNode(Opcodes.ILOAD, 6));
        hook.add(new VarInsnNode(Opcodes.ILOAD, 5));
        hook.add(new MethodInsnNode(Opcodes.INVOKESTATIC, "moi3/aawide/AaWide", "streamHeight", "(II)I", false));
        hook.add(new VarInsnNode(Opcodes.ISTORE, 5));
        hook.add(new VarInsnNode(Opcodes.ILOAD, 6));
        hook.add(new VarInsnNode(Opcodes.ILOAD, 5));
        hook.add(new MethodInsnNode(Opcodes.INVOKESTATIC, "moi3/aawide/AaWide", "streamWidth", "(II)I", false));
        hook.add(new VarInsnNode(Opcodes.ISTORE, 6));
        target.instructions.insertBefore(anchor, hook);
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        node.accept(writer);
        Files.write(Paths.get(args[1]), writer.toByteArray());
        System.out.println("Patched " + OWNER + ".startAndroidAutoService2");
    }

    private static void expectStore(MethodNode method, String getter, int local) {
        for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
            if (insn instanceof MethodInsnNode && CONFIG.equals(((MethodInsnNode) insn).owner)
                    && getter.equals(((MethodInsnNode) insn).name)) {
                AbstractInsnNode next = insn.getNext();
                while (next != null && next.getOpcode() < 0) {
                    next = next.getNext();   // skip labels, line numbers and frames
                }
                if (next.getOpcode() == Opcodes.ISTORE && ((VarInsnNode) next).var == local) {
                    return;
                }
                throw new IllegalStateException(getter + " is not stored in local " + local);
            }
        }
        throw new IllegalStateException(getter + " not found");
    }
}
