package com.example.llama

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.lifecycleScope
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.floatingactionbutton.FloatingActionButton
import kotlinx.coroutines.launch

/** Lists existing conversations; tapping one or "+" returns its id to [MainActivity]. */
class ConversationsActivity : AppCompatActivity() {
    companion object {
        const val EXTRA_CONVERSATION_ID = "conversation_id"
    }

    private val conversations = mutableListOf<Conversation>()
    private lateinit var adapter: ConversationAdapter

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_conversations)

        val recyclerView = findViewById<RecyclerView>(R.id.conversations)
        recyclerView.layoutManager = LinearLayoutManager(this)
        adapter = ConversationAdapter(conversations, ::selectConversation, ::deleteConversation)
        recyclerView.adapter = adapter

        findViewById<FloatingActionButton>(R.id.fab_new_chat).setOnClickListener {
            lifecycleScope.launch {
                val created = ConversationStore.create(applicationContext)
                finishWith(created.id)
            }
        }

        loadConversations()
    }

    private fun loadConversations() {
        lifecycleScope.launch {
            val loaded = ConversationStore.list(applicationContext)
            conversations.clear()
            conversations.addAll(loaded)
            adapter.notifyDataSetChanged()
        }
    }

    private fun selectConversation(conversation: Conversation) {
        finishWith(conversation.id)
    }

    private fun deleteConversation(conversation: Conversation) {
        lifecycleScope.launch {
            ConversationStore.delete(applicationContext, conversation.id)
            conversations.removeAll { it.id == conversation.id }
            adapter.notifyDataSetChanged()
        }
    }

    private fun finishWith(conversationId: String) {
        setResult(Activity.RESULT_OK, Intent().putExtra(EXTRA_CONVERSATION_ID, conversationId))
        finish()
    }
}
