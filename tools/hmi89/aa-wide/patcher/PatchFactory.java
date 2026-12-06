import jdk.internal.org.objectweb.asm.ClassReader;
import jdk.internal.org.objectweb.asm.ClassWriter;
import jdk.internal.org.objectweb.asm.Opcodes;
import jdk.internal.org.objectweb.asm.tree.AbstractInsnNode;
import jdk.internal.org.objectweb.asm.tree.ClassNode;
import jdk.internal.org.objectweb.asm.tree.FieldInsnNode;
import jdk.internal.org.objectweb.asm.tree.InsnList;
import jdk.internal.org.objectweb.asm.tree.InsnNode;
import jdk.internal.org.objectweb.asm.tree.MethodInsnNode;
import jdk.internal.org.objectweb.asm.tree.MethodNode;
import jdk.internal.org.objectweb.asm.tree.VarInsnNode;

import java.nio.file.Files;
import java.nio.file.Paths;

/**
 * Adds one call to tile-runtime's LocalViewHandlerFactory.createViewHandler:
 *
 *   handler = createHandler(name);
 *   AaWideHook.observe(handler, localViewPackage, name);   // inserted
 *   ...existing SettingsHook / IndividualColor wrapping unchanged...
 *
 * Usage: PatchFactory IN.class OUT.class
 */
public final class PatchFactory {
    private static final String OWNER = "de/vw/mib/view/internal/LocalViewHandlerFactory";

    public static void main(String[] args) throws Exception {
        ClassNode node = new ClassNode();
        new ClassReader(Files.readAllBytes(Paths.get(args[0]))).accept(node, 0);
        if (!OWNER.equals(node.name)) {
            throw new IllegalStateException("Unexpected class " + node.name);
        }
        int patched = 0;
        for (MethodNode method : node.methods) {
            if (!"createViewHandler".equals(method.name)
                    || !"(Ljava/lang/String;)Lde/vw/mib/viewmanager/internal/ViewHandler;".equals(method.desc)) {
                continue;
            }
            for (AbstractInsnNode insn = method.instructions.getFirst(); insn != null; insn = insn.getNext()) {
                if (insn instanceof MethodInsnNode) {
                    MethodInsnNode call = (MethodInsnNode) insn;
                    if (call.getOpcode() == Opcodes.INVOKESTATIC && "moi3/performance/AaWideHook".equals(call.owner)) {
                        throw new IllegalStateException("Already patched");
                    }
                    if (call.getOpcode() == Opcodes.INVOKESPECIAL && OWNER.equals(call.owner)
                            && "createHandler".equals(call.name)) {
                        InsnList hook = new InsnList();
                        hook.add(new InsnNode(Opcodes.DUP));
                        hook.add(new VarInsnNode(Opcodes.ALOAD, 0));
                        hook.add(new FieldInsnNode(Opcodes.GETFIELD, OWNER, "localViewPackage", "Ljava/lang/String;"));
                        hook.add(new VarInsnNode(Opcodes.ALOAD, 1));
                        hook.add(new MethodInsnNode(Opcodes.INVOKESTATIC, "moi3/performance/AaWideHook", "observe",
                                "(Ljava/lang/Object;Ljava/lang/String;Ljava/lang/String;)V", false));
                        method.instructions.insert(call, hook);
                        patched++;
                        break;
                    }
                }
            }
        }
        if (patched != 1) {
            throw new IllegalStateException("createHandler call found " + patched + " times");
        }
        ClassWriter writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        node.accept(writer);
        Files.write(Paths.get(args[1]), writer.toByteArray());
        System.out.println("Patched " + OWNER + ".createViewHandler");
    }
}
