package com.example.llama

import android.graphics.BitmapFactory
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.TextView
import androidx.recyclerview.widget.RecyclerView

data class Message(
    val id: String,
    val content: String,
    val isUser: Boolean,
    /** Path to an image file attached to this (always user) message, shown as a thumbnail and
     * sent to a vision model alongside [content]. Null for every ordinary text message. */
    val imagePath: String? = null
)

class MessageAdapter(
    private val messages: List<Message>
) : RecyclerView.Adapter<RecyclerView.ViewHolder>() {

    companion object {
        private const val VIEW_TYPE_USER = 1
        private const val VIEW_TYPE_ASSISTANT = 2
    }

    override fun getItemViewType(position: Int): Int {
        return if (messages[position].isUser) VIEW_TYPE_USER else VIEW_TYPE_ASSISTANT
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): RecyclerView.ViewHolder {
        val layoutInflater = LayoutInflater.from(parent.context)
        return if (viewType == VIEW_TYPE_USER) {
            val view = layoutInflater.inflate(R.layout.item_message_user, parent, false)
            UserMessageViewHolder(view)
        } else {
            val view = layoutInflater.inflate(R.layout.item_message_assistant, parent, false)
            AssistantMessageViewHolder(view)
        }
    }

    override fun onBindViewHolder(holder: RecyclerView.ViewHolder, position: Int) {
        val message = messages[position]
        if (holder is UserMessageViewHolder || holder is AssistantMessageViewHolder) {
            val textView = holder.itemView.findViewById<TextView>(R.id.msg_content)
            textView.text = message.content
        }
        val imageView = holder.itemView.findViewById<ImageView?>(R.id.msg_image) ?: return
        if (message.imagePath != null) {
            // Downsampled decode, not a plain decodeFile(): a full-resolution camera photo (tens
            // of megapixels) decoded straight into a bitmap for a 160dp thumbnail would needlessly
            // hold many times more memory than the thumbnail ever needs, in a RecyclerView row
            // that gets rebound repeatedly while scrolling.
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeFile(message.imagePath, bounds)
            val sampleSize = (bounds.outWidth.coerceAtLeast(1) / 160).coerceAtLeast(1)
            val opts = BitmapFactory.Options().apply { inSampleSize = sampleSize }
            imageView.setImageBitmap(BitmapFactory.decodeFile(message.imagePath, opts))
            imageView.visibility = View.VISIBLE
        } else {
            imageView.visibility = View.GONE
        }
    }

    override fun getItemCount(): Int = messages.size

    class UserMessageViewHolder(view: View) : RecyclerView.ViewHolder(view)
    class AssistantMessageViewHolder(view: View) : RecyclerView.ViewHolder(view)
}
